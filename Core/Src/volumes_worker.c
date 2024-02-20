/*
 * volumes_worker.c
 *
 *  Created on: 2-1 июн. 2-12-1 г.
 *      Author: adiga
 */

#include "volumes_worker.h"
#include "defs.h"

int main_volume = -1;
int navi_volume = -1;
int ta_volume = -1;
int voice_volume = -1;
int phone_volume = -1;

int last_main_volume = -1;
int last_navi_volume = -1;
int last_ta_volume = -1;
int last_voice_volume = -1;
int last_phone_volume = -1;

uint32_t last_send = 0;
uint8_t main_tx_buff[3];
uint8_t other_tx_buff[8];


int allDataEquals() {
	if (main_volume == last_main_volume && navi_volume == last_navi_volume
			&& ta_volume == last_ta_volume && voice_volume == last_voice_volume
			&& phone_volume == last_phone_volume) {
		return HAL_OK;
	} else {
		return HAL_ERROR;
	}
}

void volumesDoWork() {
		//Если данные не менялись, то отсылаем их раз в секунду
		if (allDataEquals() == HAL_OK) {
			if (absolute(HAL_GetTick() - last_send) >= 1000) {
				sendVolumesData();
				last_send = HAL_GetTick();
			}
		}
		//Иначе обновляем данные в течение 100 мсек
		else {
			if (absolute(HAL_GetTick() - last_send) >= 100) {
				sendVolumesData();
				last_send = HAL_GetTick();
			}
		}
}

void sendVolumesData() {

	//Заполняем массив данных для передачи основной громкости
	main_tx_buff[0] = 0x88;
	main_tx_buff[1] = getBaseVolume(main_volume);
	main_tx_buff[2] = 0x10;
	//Передаем основную громкость
//	HAL_CAN_AddTxMessage(&hcan1, &canTxHeaderMain, main_tx_buff, &tx_box);
	sendToCan1(0x2D8, 3, main_tx_buff);

	//Заполняем массив данных для передач
	other_tx_buff[0] = 0x0C;
	other_tx_buff[1] = 0x77;
	other_tx_buff[2] = 0x77;
	other_tx_buff[3] = 0x31;
	other_tx_buff[4] = getBaseVolume(navi_volume);
	other_tx_buff[5] = getBaseVolume(ta_volume);
	other_tx_buff[6] = getBaseVolume(phone_volume);
	other_tx_buff[7] = getBaseVolume(voice_volume);
	//Передаем остальные уровни
//	HAL_CAN_AddTxMessage(&hcan1, &canTxHeaderOther, other_tx_buff, &tx_box);
	sendToCan1(0x2D9, 8, other_tx_buff);

	//указываем что последним передавать
	last_main_volume = main_volume;
	last_navi_volume = navi_volume;
	last_phone_volume = phone_volume;
	last_ta_volume = ta_volume;
	last_voice_volume = voice_volume;
}

int getBaseVolume(int volume) {
	if (volume > 0 && volume <= 30) {
		return volume * 8 + 2;
	} else {
		return 2;
	}
}

