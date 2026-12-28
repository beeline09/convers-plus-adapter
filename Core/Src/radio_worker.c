/*
 * radio_worker.c
 *
 *  Created on: Jun 30, 2020
 *      Author: adiga
 */

#include "radio_worker.h"

//int RDS_LENGTH = 8;

//Частота ФМ в сотнях килогерц: 74.0 МГц - это 7400
uint32_t radio_fm_x100 = 7400;
int radio_mw_freq = 153;
int radio_channel = 0;
char radio_rds[RDS_LENGTH] = { 0x20, };
char radio_last_rds[RDS_LENGTH] = { 0x00, };
int radio_ta_enabled = 0;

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

/**
 * Отправляет строку RDS на приборку. В кадре нет нулей: конец короткой строки - пробелы.
 * Пробелы подставляются только в кадр, а radio_last_rds остаётся равной тексту, с которым её сравнивают
 */
void sendRDS(char text[]) {
	uint8_t frame[RDS_LENGTH];
	for (int i = 0; i < RDS_LENGTH; i++) {
		radio_last_rds[i] = text[i];
		frame[i] = text[i] == 0 ? 0x20 : text[i];
	}
	sendToCan1(0x1E9, 8, frame);
}

/**
 * На строке RDS - навигационный текст, если навигация включена и текст задан, иначе текст радио.
 * Кадр уходит, когда текст изменился, и ещё раз в секунду, пока он тот же
 */
void jobRDS() {
	char *text = radio_rds;
	if (isNaviTextEmpty() == 0 && navi_enabled == 1) {
		text = navi_text;
	}
	uint32_t now = HAL_GetTick();
	if (absolute(now - lastRDSSend) < 1000
			&& compareArrays(radio_last_rds, text, RDS_LENGTH) != 0) {
		return;
	}
	sendRDS(text);
	lastRDSSend = now;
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
			uint16_t freqFM = (uint16_t) (((int) radio_fm_x100 - 7600) / 5);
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
		//Бит 2 третьего байта: магнитола отдаёт список станций. Без него (03/08, как было) приборка запрашивает
		//только банк 5, с ним - банк того диапазона, что играет (проверено на стенде 26.12.2026: FM1 -> банк 1,
		//затем записи 7...10 по одной, как в записи штатной Sony 2018 года). Биты TA (03 - объявление, 08 - нет) как были
		uint8_t taPacket[5] = { 0x00, 0x0C, 0xE4, 0x03 | 0x04, 0x00 };
		if (radio_ta_enabled == 1
				|| (navi_enabled == 1 && isNaviTextEmpty() == 0)) {
			taPacket[3] = 0x03 | 0x04;
		} else {
			taPacket[3] = 0x08 | 0x04;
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
