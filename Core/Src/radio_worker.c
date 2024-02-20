/*
 * radio_worker.c
 *
 *  Created on: Jun 30, 2020
 *      Author: adiga
 */

#include "radio_worker.h"

//int RDS_LENGTH = 8;

double radio_fm_freq = 74.0;
int radio_mw_freq = 153;
int radio_channel = 0;
char radio_rds[RDS_LENGTH] = { 0x20, };
char radio_last_rds[RDS_LENGTH] = { 0x20, };
int radio_ta_enabled = 0;

char navi_text[RDS_LENGTH];

enum RADIO_MODE radioMode = FM1;

uint32_t lastRDSSend = 0;
uint32_t lastRadioSend = 0;

void clearRds() {
	for (int i = 0; i < RDS_LENGTH; i++) {
		radio_rds[i] = 0x20;
	}
}

void radioDoWork() {
	jobRDS();
	jobRadioModes();
}

int ff = -1;

void sendRDS() {
	for (int i = 0; i < RDS_LENGTH; i++) {
		if (radio_last_rds[i] == 0x00) {
			radio_last_rds[i] = 0x20;
		}
	}

	/*uint8_t test[255];
	for (int i = 0; i < 255; i++) {
		test[i] = i;
	}

	if (ff > 255) {
		ff = 0;
	}

	if (ff <200) {
		uint8_t tst1[8];
		tst1[0] = 0x31;
		tst1[1] = 0xE;
		tst1[2] = 0xF;
		tst1[3] = 0x10;
		tst1[4] = 0x11;
		tst1[5] = 0x12;
		tst1[6] = 0x13;
		tst1[7] = 0x31;
		ff = 0;
		sendToCan1(0x1E9, 8, tst1);
	} else {

		uint8_t tst1[8];

		tst1[0] = test[ff];
		tst1[1] = test[ff + 1];
		tst1[2] = test[ff + 2];
		tst1[3] = test[ff + 3];
		tst1[4] = test[ff + 4];
		tst1[5] = test[ff + 5];
		tst1[6] = test[ff + 6];
		tst1[7] = test[ff + 7];
		sendToCan1(0x1E9, 8, tst1);

		ff += 8;
	}*/

	sendToCan1(0x1E9, 8, radio_last_rds);

}

void jobRDS() {
	if ((isNaviTextEmpty() == 0 && navi_enabled == 1)) {
		if (absolute(HAL_GetTick() - lastRDSSend) >= 1000
				|| compareArrays(radio_last_rds, navi_text, 8) == 0) {
//			sendToCan1(0x1E9, 8, navi_text);
			for (int i = 0; i < RDS_LENGTH; i++) {
				radio_last_rds[i] = navi_text[i];
			}
			sendRDS();
			lastRDSSend = HAL_GetTick();
		}
	} else {
		if (absolute(HAL_GetTick() - lastRDSSend) >= 1000
				|| compareArrays(radio_last_rds, radio_rds, 8) == 0) {
//			sendToCan1(0x1E9, 8, radio_rds);
			for (int i = 0; i < RDS_LENGTH; i++) {
				radio_last_rds[i] = radio_rds[i];
			}
			sendRDS();
			lastRDSSend = HAL_GetTick();
		}
	}

}

void jobRadioModes() {
	if (absolute(HAL_GetTick() - lastRadioSend) >= 1000) {
		//1F1 8 00 00 81 08 00 00 00 00
		uint8_t stPacket1[8] =
				{ 0x00, 0x00, 0x81, 0x08, 0x00, 0x00, 0x00, 0x00 };
		sendToCan1(0x1F1, 8, stPacket1);

		//"t2D57${rMode}FFFFFF${if (isFMMode()) freqFM else freqMW}49"
		uint8_t modeAndFreqPacket[7] = { 0x01, 0xFF, 0xFF, 0xFF, 0x00, 0x00,
				0x49 };

		switch (radioMode) {
		case FM1:
			modeAndFreqPacket[0] = 0x01;
			break;
		case FM2:
			modeAndFreqPacket[0] = 0x02;
			break;
		case FM3:
			modeAndFreqPacket[0] = 0x06;
			break;
		case FM_AST:
			modeAndFreqPacket[0] = 0x03;
			break;
		case MW:
			modeAndFreqPacket[0] = 0x04;
			break;
		case LW:
			modeAndFreqPacket[0] = 0x05;
			break;
		default:
			modeAndFreqPacket[0] = 0x01;
		}

		if (radioMode == FM1 || radioMode == FM2 || radioMode == FM3
				|| radioMode == FM_AST) {
			//val freqFM = ((frequency * 100 - 7600) / 5).toInt().getHexValString(4)
			uint16_t freqFM = (uint16_t) (((int) (radio_fm_freq * 100.0) - 7600)
					/ 5);
			uint8_t bt1 = BYTE_0(freqFM);
			uint8_t bt2 = BYTE_1(freqFM);
			modeAndFreqPacket[4] = bt2;
			modeAndFreqPacket[5] = bt1;
		} else {
			//val freqMW = (frequencyMW - 153).getHexValString(4)
			uint16_t freqMW = radio_mw_freq - 153;
			uint8_t bt1 = BYTE_0(freqMW);
			uint8_t bt2 = BYTE_1(freqMW);
			modeAndFreqPacket[4] = bt2;
			modeAndFreqPacket[5] = bt1;
		}
		sendToCan1(0x2D5, 7, modeAndFreqPacket);

		//sendMessage("t 1E6 5 00 0C E4 ${taVal} 00")
		uint8_t taPacket[5] = { 0x00, 0x0C, 0xE4, 0x03, 0x00 };
		if (radio_ta_enabled == 1
				|| (navi_enabled == 1 && isNaviTextEmpty() == 0)) {
			taPacket[3] = 0x03;
		} else {
			taPacket[3] = 0x08;
		}
		sendToCan1(0x1E6, 5, taPacket);

		//val stNumber = (96 + stationNumber).getHexValString(2)
		//sendMessage("t 2DC 8 ${stNumber} FF 00 00 00 00 00 00") // 1-й байт: 60 - исчезает номер станции. 61 и далее до 7E - номер станции начиная с 1 до 30
		uint8_t stnPacket[8] = { 96 + radio_channel, 0xFF, 0x00, 0x00, 0x00,
				0x00, 0x00, 0x00 };
		sendToCan1(0x2DC, 8, stnPacket);
		lastRadioSend = HAL_GetTick();
	}
}
