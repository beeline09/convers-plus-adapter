/*
 * navi_worker.c
 *
 *  Created on: Jul 1, 2020
 *      Author: adiga
 */

#include "navi_worker.h"
#include "defs.h"
#include "reverse_channel.h"
#include <stdint.h>

enum NAVI_MODE navi_mode = NAVI_MODE_DISTANCE_WITH_PROGRESS;
//Расстояние в милях: старший бит режима NM (режимы 2 и 3), только при NAVI_MILES_MODES
uint8_t navi_miles = 0;
//Расстояние до манёвра в сотнях метров, всё расстояние в десятых долях километра
uint32_t navi_distance_x100 = 0;
uint32_t navi_full_distance_x10 = 0;
uint8_t navi_progress = 0;
int navi_enabled = 0;
char navi_text[RDS_LENGTH] = { 0, };

//Когда приборка получила последний блок навигации
uint32_t lastNaviSendDistance = 0;
uint32_t lastNaviSendOff = 0;
uint32_t lastNaviSendArrows = 0;

//Блок навигации целиком: два кадра ISO-TP по восемь байт
#define NAVI_BLOCK_FRAMES 2
#define NAVI_BLOCK_SIZE (NAVI_BLOCK_FRAMES * 8)

//Приборка забывает блок навигации примерно через 1,2 с: сбрасывает флаги "навигация идёт" (полоса "Навиг."
//пропадает), пока не придёт следующий. Как в исходной прошивке (кадр дистанции каждые 500 мс), блок уходит
//постоянно с этим периодом - изменился он или нет
#define NAVI_INTERVAL_MS 500
//Блок "навигация выключена" уходит один раз на каждое выключение, а не в каждом проходе цикла
static uint8_t naviOffSent = 0;

int isNaviTextEmpty() {
	for (int i = 0; i < RDS_LENGTH; i++) {
		if (navi_text[i] != 0) {
			return 0;
		}
	}

	return 1;
}

uint8_t naviSourceState(void) {
	return navi_enabled ? 0x80 : 0xC0;
}

/**
 * Собирает блок навигации - оба кадра ISO-TP: расстояние, прогресс и стрелку. В старшем бите режима -
 * мили (NAVI_MILES_MODES), приборка тогда считает дистанцию в ярдах и милях
 */
static void buildNaviBlock(uint8_t block[]) {
	uint16_t dis = 0;
	uint8_t mod = 0x00;
	if (navi_mode == NAVI_MODE_DISTANCE_WITH_PROGRESS) {
		dis = (uint16_t) navi_distance_x100;
		mod = 0x00;
	} else if (navi_mode == NAVI_MODE_ONLY_DISTANCE) {
		dis = (uint16_t) navi_full_distance_x10;
		mod = 0x01;
	}
	mod |= navi_miles != 0 ? 0x02 : 0x00;

	uint8_t bt1 = BYTE_0(dis);
	uint8_t bt2 = BYTE_1(dis);
	//255 - (routeProgress * 255 / 100)
	uint8_t prog = 255 - (navi_progress * 255 / 100);

	//"4C0 8 10 08 22 ${mode} ${dist} ${prStr} 01\r"
	uint8_t distArr[8] = { 0x10, 0x08, 0x22, mod, bt1, bt2, prog, 0x01 };
	//"t4C0821${arrowCode.toUpperCase(Locale.US)}0C 00 00 00 00 00\r"
	uint8_t arrowsArr[8] = { 0x21, navi_current_arrow.byte1,
			navi_current_arrow.byte2, 0x0C, 0x00, 0x00, 0x00, 0x00 };
	for (int i = 0; i < 8; i++) {
		block[i] = distArr[i];
		block[8 + i] = arrowsArr[i];
	}
}

//Первый кадр блока - расстояние. Второй (sendArrows) должен идти за ним: только вместе они образуют
//сообщение ISO-TP, которое приборка разберёт
void sendDistance() {
	uint8_t block[NAVI_BLOCK_SIZE];
	buildNaviBlock(block);
	sendToCan1(0x4C0, 8, block);
}

//Второй кадр блока - стрелка. Сам по себе, без первого кадра перед ним, приборкой игнорируется:
//её приёмник ISO-TP ждёт его только после первого кадра, а второй лишний - тоже отбрасывает.
//Стрелка уходит в составе блока - см. naviDoWork()
void sendArrows() {
//"t4C0821${arrowCode.toUpperCase(Locale.US)}0C 00 00 00 00 00\r"
	uint8_t arrowsArr[8] = { 0x21, navi_current_arrow.byte1,
			navi_current_arrow.byte2, 0x0C, 0x00, 0x00, 0x00, 0x00 };
	sendToCan1(0x4C0, 8, arrowsArr);
}

void sendNaviOff() {
	//Раньше здесь шлись "4C0 8 10 00 00 00 00 00 00 00 00" и "4C0 8 21 00 00 00 00 00 00 00 00":
	//у сообщения нулевой длины и типа 0 в приборке обработчика нет, они ничего не делали.
	//Блок с парой (код 01, набор 00) приборку сбрасывает: набор 0 - это конец навигации,
	//полоса "Навиг." и стрелка пропадают (пункт "Навигация" в меню от него не зависит)
	uint8_t nArr1[8] = { 0x10, 0x08, 0x22, 0x01, 0x00, 0x00, 0x00, 0x01 };
	uint8_t nArr2[8] = { 0x21, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };
	sendToCan1(0x4C0, 8, nArr1);
	sendToCan1(0x4C0, 8, nArr2);
	lastNaviSendOff = HAL_GetTick();
}

void naviDoWork() {
	if (navi_enabled == 1) {
		naviOffSent = 0;
		uint8_t block[NAVI_BLOCK_SIZE];
		buildNaviBlock(block);
		//Пока приложение посылает на 0x4C0 своё сообщение, блок не шлётся: он оборвал бы приём
		if (absolute(HAL_GetTick() - lastNaviSendDistance) >= NAVI_INTERVAL_MS
				&& appBusyOn(0x4C0) == 0) {
			sendToCan1(0x4C0, 8, block);
			sendToCan1(0x4C0, 8, block + 8);
			lastNaviSendDistance = HAL_GetTick();
		}
	} else if (naviOffSent == 0 && appBusyOn(0x4C0) == 0) {
		sendNaviOff();
		naviOffSent = 1;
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
