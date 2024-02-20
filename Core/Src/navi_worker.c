/*
 * navi_worker.c
 *
 *  Created on: Jul 1, 2020
 *      Author: adiga
 */

#include "navi_worker.h"
#include "defs.h"
#include <stdint.h>

enum NAVI_MODE navi_mode = NAVI_MODE_DISTANCE_WITH_PROGRESS;
double navi_distance_to_maneuver = 0;
double navi_full_distance = 0;
uint8_t navi_progress = 0;
int navi_enabled = 0;
char navi_text[RDS_LENGTH] = { 0, };

uint32_t lastNaviSendDistance = 0;
uint32_t lastNaviSendOff = 0;
uint32_t lastNaviSendArrows = 0;

int isNaviTextEmpty() {
	for (int i = 0; i < RDS_LENGTH; i++) {
		if (navi_text[i] != 0) {
			return 0;
		}
	}

	return 1;
}

void sendDistance() {
	uint16_t dis = 0;
	uint8_t mod = 0x00;
	if (navi_mode == NAVI_MODE_DISTANCE_WITH_PROGRESS) {
		dis = (uint16_t) (navi_distance_to_maneuver * 100);
		mod = 0x00;
	} else if (navi_mode == NAVI_MODE_ONLY_DISTANCE) {
		dis = (uint16_t) (navi_full_distance);
		mod = 0x01;
	}

	uint8_t bt1 = BYTE_0(dis);
	uint8_t bt2 = BYTE_1(dis);
	//255 - (routeProgress * 255 / 100)
	uint8_t prog = 255 - (navi_progress * 255 / 100);

	//"4C0 8 10 08 22 ${mode} ${dist} ${prStr} 01\r"
	uint8_t distArr[8] = { 0x10, 0x08, 0x22, mod, bt1, bt2, prog, 0x01 };
	sendToCan1(0x4C0, 8, distArr);
}

void sendArrows() {
//"t4C0821${arrowCode.toUpperCase(Locale.US)}0C 00 00 00 00 00\r"
	uint8_t arrowsArr[8] = { 0x21, navi_current_arrow.byte1,
			navi_current_arrow.byte2, 0x0C, 0x00, 0x00, 0x00, 0x00 };
	sendToCan1(0x4C0, 8, arrowsArr);
}

void sendNaviOff() {
	//sendMessage("t4C081000000000000000\r")
	//sendMessage("t4C082100000000000000\r")
	uint8_t nArr1[8] = {0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
	uint8_t nArr2[8] = {0x21, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
	sendToCan1(0x4C0, 8, nArr1);
	sendToCan1(0x4C0, 8, nArr2);
}

void naviDoWork() {
	if (navi_enabled == 1) {
		if (absolute(HAL_GetTick() - lastNaviSendDistance) >= 500) {
			sendDistance();
			lastNaviSendDistance = HAL_GetTick();
		}
		if (absolute(HAL_GetTick() - lastNaviSendArrows) >= 200) {
			sendArrows();
			lastNaviSendArrows = HAL_GetTick();
		}

	} else {
		if (absolute(HAL_GetTick() - lastNaviSendOff) >= 1000) {
			sendNaviOff();
			lastNaviSendOff = HAL_GetTick();
		}
	}
}

void clearNaviText() {
	for (int i = 0; i < RDS_LENGTH; i++) {
		navi_text[i] = 0;
	}
}

const struct navi_arrow navi_arrows[57] = { { 0xcc, 0x0c }, // Пустой экран"
		{ 0x01, 0x03 }, // Прямо"
		{ 0x0c, 0x03 }, // Налево 45º"
		{ 0x36, 0x03 }, // Налево 90º"
		{ 0x4c, 0x03 }, // Налево 135º"
		{ 0x8c, 0x03 }, // Направо 135º"
		{ 0xb6, 0x03 }, // Направо 90º"
		{ 0xcc, 0x03 }, // Направо 45º"
		{ 0x01, 0x06 }, // Перестроение в левый ряд"
		{ 0xa0, 0x06 }, // Перестроение в правый ряд"
		{ 0x00, 0x09 }, // Движение вперед. Съезды с обеих сторон."
		{ 0x01, 0x07 }, // Держитесь левого ряда"
		{ 0xa0, 0x07 }, // Держитесь правого ряда"
		{ 0x01, 0x09 }, // Поверните налево"
		{ 0xa0, 0x09 }, // Поверните направо"
		{ 0x01, 0x04 }, // Разворот с левой полосы"
		{ 0x01, 0x05 }, // Разворот с правой полосы"
		{ 0x9b, 0x0c }, // Круговое движение 1"
		{ 0xa6, 0x0c }, // Круговое движение 2"
		{ 0xb6, 0x0c }, // Круговое движение 3"
		{ 0xdb, 0x0c }, // Круговое движение 4"
		{ 0xe6, 0x0c }, // Круговое движение 5"
		{ 0xf6, 0x0c }, // Круговое движение 6"
		{ 0x1b, 0x0c }, // Круговое движение 7"
		{ 0x26, 0x0c }, // Круговое движение 8"
		{ 0x36, 0x0c }, // Круговое движение 9"
		{ 0x5b, 0x0c }, // Круговое движение 10"
		{ 0x66, 0x0c }, // Круговое движение 11"
		{ 0x76, 0x0c }, // Круговое движение 12"
		{ 0xa0, 0x0e }, // Квадратное движение 1"
		{ 0xa8, 0x0e }, // Квадратное движение 2"
		{ 0xb8, 0x0e }, // Квадратное движение 3"
		{ 0xc8, 0x0e }, // Квадратное движение 4"
		{ 0xd8, 0x0e }, // Квадратное движение 5"
		{ 0xe8, 0x0e }, // Квадратное движение 6"
		{ 0x08, 0x0e }, // Квадратное движение 7"
		{ 0x00, 0x0e }, // Квадратное движение 8"
		{ 0x01, 0x10 }, // Компас"
		{ 0x01, 0x13 }, // Финиш"
		{ 0x01, 0x20 }, // Напр.движ. 0º (Север)"
		{ 0x0c, 0x20 }, // Напр.движ. 22.5º"
		{ 0x1b, 0x20 }, // Напр.движ. 45º (С-З)"
		{ 0x26, 0x20 }, // Напр.движ. 67.5º"
		{ 0x36, 0x20 }, // Напр.движ. 90º (Запад)"
		{ 0x4c, 0x20 }, // Напр.движ. 112.5º"
		{ 0x5b, 0x20 }, // Напр.движ. 135º (Ю-З)"
		{ 0x66, 0x20 }, // Напр.движ. 157.5º"
		{ 0x76, 0x20 }, // Напр.движ. 180º (Юг)"
		{ 0x8c, 0x20 }, // Напр.движ. 202.5º"
		{ 0x9b, 0x20 }, // Напр.движ. 225º (Ю-В)"
		{ 0xa6, 0x20 }, // Напр.движ. 247.5º"
		{ 0xb6, 0x20 }, // Напр.движ. 270º (Восток)"
		{ 0xcc, 0x20 }, // Напр.движ. 292.5º"
		{ 0xdb, 0x20 }, // Напр.движ. 315º (С-В)"
		{ 0xe6, 0x20 }, // Напр.движ. 337.5º"
		{ 0xf6, 0x20 }, // Напр.движ. 360º (Север)"
		{ 0x01, 0x23 } // Песочные часы"
};

struct navi_arrow navi_current_arrow = { 0xcc, 0x0c }; // Пустой экран";
