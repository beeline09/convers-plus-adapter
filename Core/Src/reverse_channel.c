/*
 * reverse_channel.c
 *
 *  Обратный канал. Приборка спрашивает головное устройство кадрами 0x1EE...0x1F3, 0x1F8...0x1FC и 0x4CE (модуль телефона)
 *  (подтверждено логом шины 2018 года: 1F3 - запрос списка, 1F1 - список станций):
 *  адаптер пересылает их приложению событиями протокола v2 (link_v2.c), а приложение отвечает само - присылает
 *  кадры и целые сообщения, они уходят на шину автомобиля как есть. Что ответить, адаптер не решает.
 *  Здесь же - то, чем приложение распоряжается само: циклические кадры, as-built, заглушение своих кадров адаптера.
 *
 *  Created on: Dec 23, 2025
 *      Author: adiga
 */

#include "reverse_channel.h"
#include "link_v2.h"
#include "defs.h"        // absolute(): сравнение интервалов по HAL_GetTick()
#include <string.h>

//Действия водителя: приборка шлёт их по нажатию кнопок, и приложению они нужны все. 0x4CE - канал, которым приборка
//говорит с модулем телефона (ISO-TP: первый кадр 1n, части 2n; ответ и подтверждение потока модуль шлёт на 0x4C6).
//0x1FC - запрос списка модуля USB: приборка шлёт по кадру на каждую запись списка, одинаковые кадры подряд с промежутком
//около 0,4 с (список из десяти записей - пять кадров), и ответ на каждый ждёт пять секунд - кадр, пропущенный из-за
//периода, оставил бы список недогруженным
//0x610 - событие страницы «Android» мода прошивки приборки (FordConversPlusMod): клавиша и строка под курсором,
//приложение отвечает страницей в диапазоне 0x600…0x6FF
static const uint32_t commandIds[] = { 0x1EE, 0x1EF, 0x1F0, 0x1F1, 0x1F2, 0x1F3, 0x1FC, 0x4CE, 0x610 };
//Состояние приборки: эти кадры она шлёт циклически, пока открыто меню. Не изменившийся кадр приложение
//получает не чаще, чем раз в STATUS_REPEAT_MS, изменившийся - сразу
static const uint32_t statusIds[] = { 0x1F8, 0x1F9, 0x1FA, 0x1FB };
#define COMMAND_COUNT (sizeof(commandIds) / sizeof(commandIds[0]))
#define STATUS_COUNT (sizeof(statusIds) / sizeof(statusIds[0]))
#define FORWARDED_COUNT (COMMAND_COUNT + STATUS_COUNT)
#define STATUS_REPEAT_MS 500

//Сообщение приложения идёт на приборку по ISO-TP: первый кадр 1n, за ним части 2n. Пока части идут,
//свой кадр адаптера с тем же id (теги, RDS, навигация) оборвал бы приём сообщения. Части приходят
//блоками по восемь с промежутком между блоками, поэтому перерыв в целую секунду - это уже не сообщение
#define APP_MESSAGE_TIMEOUT_MS 1000

//Собственный кадр адаптера контроллер слышит, как любой другой на шине. В радио- и MP3-режимах адаптер сам шлёт
//0x1F1, и пересланный приложению такой кадр выглядел бы запросом приборки списка станций (приложение открывает
//страницу по каждому запросу). Кадр, только что ушедший с адаптера на этом id с теми же байтами, не пересылается.
//Кадры уходят подряд, и эхо первого приходит, когда второй уже отправлен: поэтому последний свой кадр хранится
//для каждого пересылаемого id отдельно
#define OWN_ECHO_MS 200
typedef struct {
	uint8_t dlc;
	uint8_t data[8];
	uint32_t at;
} OwnFrame;
static OwnFrame ownFrames[FORWARDED_COUNT];

//Последний кадр каждого статусного id и момент, когда он ушёл приложению
static uint8_t lastStatus[sizeof(statusIds) / sizeof(statusIds[0])][8];
static uint32_t lastStatusAt[sizeof(statusIds) / sizeof(statusIds[0])] = { 0, };
static uint8_t statusKnown[sizeof(statusIds) / sizeof(statusIds[0])] = { 0, };

//Сообщение приложения: на каком id идёт и сколько байтов ещё не ушло; appId 0 - ничего не идёт
static uint32_t appId = 0;
static uint16_t appRemaining = 0;
static uint32_t appLastFrameAt = 0;

//Есть ли id среди перечисленных
static int listed(const uint32_t ids[], int count, uint32_t id) {
	for (int i = 0; i < count; i++) {
		if (ids[i] == id) {
			return 1;
		}
	}
	return 0;
}

//Номер кадра среди всех, которые пересылаются приложению (команды, затем статусы); -1 - его не пересылают
static int forwardedIndex(uint32_t id) {
	int index = 0;
	for (int i = 0; i < COMMAND_COUNT; i++, index++) {
		if (commandIds[i] == id) {
			return index;
		}
	}
	for (int i = 0; i < STATUS_COUNT; i++, index++) {
		if (statusIds[i] == id) {
			return index;
		}
	}
	return -1;
}

void ownFrameSent(uint32_t id, const uint8_t data[], uint8_t dlc) {
	int own = forwardedIndex(id);
	if (own < 0) {
		return;
	}
	OwnFrame *frame = &ownFrames[own];
	frame->dlc = dlc < 8 ? dlc : 8;
	for (uint8_t i = 0; i < 8; i++) {
		frame->data[i] = i < frame->dlc ? data[i] : 0;
	}
	frame->at = HAL_GetTick();
}

//Решает, пересылать ли кадр приложению (собственное эхо и не изменившиеся статусы не пересылают), и пересылает
//портам v2 событием CLUSTER_FRAME
void clusterFrameReceived(uint32_t id, const uint8_t data[], uint8_t dlc) {
	int own = forwardedIndex(id);
	if (own >= 0) {
		OwnFrame *frame = &ownFrames[own];
		if (HAL_GetTick() - frame->at < OWN_ECHO_MS && frame->dlc == dlc
				&& memcmp(frame->data, data, dlc) == 0) {
			return;
		}
	}
	//Подтверждение потока приборки на сообщение приложения и её сообщения по 0x4CE - делу протокола v2
	linkV2CanFrame(id, data, dlc);
	if (listed(commandIds, sizeof(commandIds) / sizeof(commandIds[0]), id)) {
		linkV2Forward(id, data, dlc);
		return;
	}
	if (!listed(statusIds, sizeof(statusIds) / sizeof(statusIds[0]), id)) {
		return;
	}
	//Статусный кадр: индекс в таблицах - по порядку id
	uint8_t index = 0;
	while (statusIds[index] != id) {
		index++;
	}
	uint8_t frame[8] = { 0, };
	for (uint8_t i = 0; i < dlc && i < 8; i++) {
		frame[i] = data[i];
	}
	uint32_t now = HAL_GetTick();
	if (statusKnown[index] && memcmp(lastStatus[index], frame, 8) == 0
			&& now - lastStatusAt[index] < STATUS_REPEAT_MS) {
		return;
	}
	memcpy(lastStatus[index], frame, 8);
	statusKnown[index] = 1;
	lastStatusAt[index] = now;
	linkV2Forward(id, frame, 8);
}

//Приложение передаёт на этом id своё сообщение по частям (первый кадр - 1n, части - 2n): запоминает, сколько
//байтов ещё не ушло, - свои кадры адаптера с этим id оборвали бы приём сообщения (appBusyOn)
void appFrameTrack(uint32_t id, const uint8_t bytes[]) {
	uint32_t now = HAL_GetTick();
	if ((bytes[0] >> 4) == 1) {
		//Первый кадр несёт длину сообщения и шесть его байтов
		uint16_t messageLength = (uint16_t) (((bytes[0] & 0xF) << 8) | bytes[1]);
		appId = id;
		appRemaining = messageLength > 6 ? messageLength - 6 : 0;
		appLastFrameAt = now;
	} else if (appId == id && (bytes[0] >> 4) == 2) {
		//Очередная часть несёт семь байтов
		appRemaining = appRemaining > 7 ? appRemaining - 7 : 0;
		appLastFrameAt = now;
	}
}

//Потоки пункта «Android» мода приборки (FordConversPlusMod): 0x601 — начало (байт 1 — номер куска, байт 2 — сколько
//кусков, байт 3 — вид: 1 страница, 2 иконка строки, 3 картинка страницы воспроизведения), 0x600 — кусок (байт 0 — номер),
//0x602 — конец. Приборка доверяет тому, что приходит; адаптер не пропускает испорченное: кусок без начала или вне
//счёта, картинку не того размера, что объявлен (ширина и высота 1…128, всего байт = ширина × высота — первый кусок
//несёт заголовок). Испорченный поток не уходит до его конца. Остальные кадры проходят как шли.
#define MOD_STREAM_BEGIN 0x601u
#define MOD_STREAM_DATA 0x600u
#define MOD_STREAM_COMMIT 0x602u
#define MOD_STREAM_KIND_PICTURE 3u
#define MOD_PICTURE_MAX_SIDE 128u
static uint8_t modPieces = 0;   //кусков в открытом потоке; 0 — потока нет
static uint8_t modKind = 0;
static uint8_t modSeq = 0;
static uint8_t modBad = 0;

int modStreamOk(uint32_t id, uint8_t dlc, const uint8_t bytes[]) {
	if (id < MOD_STREAM_DATA || id > MOD_STREAM_BEGIN + 1 || dlc != 8)
		return id < MOD_STREAM_DATA || id > MOD_STREAM_BEGIN + 1;
	if (id == MOD_STREAM_BEGIN) {
		modPieces = bytes[2];
		modKind = bytes[3];
		modSeq = bytes[1];
		modBad = modPieces < 1 || modPieces > 36 || (modKind == MOD_STREAM_KIND_PICTURE && modSeq > MOD_PICTURE_MAX_SIDE);
		return !modBad;
	}
	if (modPieces == 0 || modBad)
		return 0;
	if (id == MOD_STREAM_DATA) {
		if (bytes[0] >= modPieces) {
			modBad = 1;
			return 0;
		}
		if (modKind == MOD_STREAM_KIND_PICTURE && modSeq == 0 && bytes[0] == 0) {
			uint16_t w = bytes[1], h = bytes[2], total = (uint16_t) ((bytes[3] << 8) | bytes[4]);
			if (w == 0 || h == 0 || w > MOD_PICTURE_MAX_SIDE || h > MOD_PICTURE_MAX_SIDE
					|| (uint32_t) w * h != total) {
				modBad = 1;
				return 0;
			}
		}
		return 1;
	}
	modPieces = 0;
	return 1;
}

//Циклические кадры приложения: оно изображает любую магнитолу (Blaupunkt с навигацией и телефоном,
//USB/Bluetooth-модуль), а адаптер держит периоды: по USB и Bluetooth они зависели бы от линии, а приборка ждёт
//кадры вовремя. Кадры идут в любом режиме; там, где кадр задан, собственный кадр адаптера с этим id не уходит
//(cyclicActive), а в режиме «сырой магнитолы» собственных кадров нет вовсе. Команда SET_FRAME протокола v2
#define CYCLIC_MAX 16
#define CYCLIC_PERIOD_MIN_MS 20
#define CYCLIC_PERIOD_MAX_MS 60000
typedef struct {
	uint32_t id;              //0 - место свободно
	uint16_t period;
	uint8_t data[8];
	uint32_t last;
} CyclicFrame;
static CyclicFrame cyclicFrames[CYCLIC_MAX];

//Задаёт циклический кадр (id, период в миллисекундах, 8 байтов) или заменяет кадр с этим id. Возвращает 1, 0 - если
//аргументы не годятся (id не из шины автомобиля, период вне 20…60000 мс), 2 - если таблица полна
int cyclicSet(uint32_t id, uint32_t period, const uint8_t bytes[]) {
	if (id == 0 || id > 0x7FF || period < CYCLIC_PERIOD_MIN_MS || period > CYCLIC_PERIOD_MAX_MS) {
		return 0;
	}
	CyclicFrame *slot = 0;
	for (int k = 0; k < CYCLIC_MAX; k++) {
		if (cyclicFrames[k].id == id) {
			slot = &cyclicFrames[k];
			break;
		}
	}
	if (slot == 0) {
		for (int k = 0; k < CYCLIC_MAX; k++) {
			if (cyclicFrames[k].id == 0) {
				slot = &cyclicFrames[k];
				break;
			}
		}
	}
	if (slot == 0) {
		return 2;
	}
	slot->id = id;
	slot->period = (uint16_t) period;
	memcpy(slot->data, bytes, 8);
	//Первый кадр уходит сразу: приборке нечего ждать период, чтобы узнать о магнитоле
	slot->last = HAL_GetTick() - period;
	return 1;
}

//Убирает циклический кадр с этим id; такого не было - тоже хорошо
void cyclicRemove(uint32_t id) {
	for (int k = 0; k < CYCLIC_MAX; k++) {
		if (cyclicFrames[k].id == id) {
			cyclicFrames[k].id = 0;
		}
	}
}

//Сколько циклических кадров задано
uint8_t cyclicCount(void) {
	uint8_t count = 0;
	for (int k = 0; k < CYCLIC_MAX; k++) {
		if (cyclicFrames[k].id != 0) {
			count++;
		}
	}
	return count;
}

//Конфигурация магнитолы, о которой приложение сообщает командой ASBUILT: например, 0x187 = 6 — магнитола
//с навигацией. В машине as-built приборки кодируется диагностикой, кадрами его не поменять, поэтому адаптер
//ничего с ним не делает: команду видит стенд (ConversPlusSimulator) и ставит по ней выключатели своей
//«Конфигурации». Хранится последнее значение каждого адреса
#define ASBUILT_MAX 12
static uint32_t asbuiltAddr[ASBUILT_MAX];
static uint8_t asbuiltValue[ASBUILT_MAX];

//Запоминает значение as-built адреса (адаптер его только помнит - см. выше)
void asbuiltSet(uint32_t addr, uint32_t value) {
	int free = -1;
	for (int k = 0; k < ASBUILT_MAX; k++) {
		if (asbuiltAddr[k] == addr && asbuiltValue[k] != 0) {
			asbuiltValue[k] = (uint8_t) value;
			return;
		}
		if (free < 0 && asbuiltValue[k] == 0) {          //значение 0 - место свободно: нулевой as-built не бывает
			free = k;
		}
	}
	if (free >= 0) {
		asbuiltAddr[free] = addr;
		asbuiltValue[free] = (uint8_t) value;
	}
	//места не хватило - запоминать некуда, это не ошибка
}

//Заглушить собственный кадр адаптера с этим id до смены режима (команда MUTE протокола v2; 0 — снова пустить).
//Нужно там, где кадр устройства адаптера противоречит изображаемой магнитоле (свой 4DC адаптера оставляет пункт
//«Дополнит. входа», хотя в приложении вход выключен), а подставить на его место нечего. Как и циклические кадры,
//глушение относится к текущему режиму и снимается при его смене
#define MUTED_MAX 8
static uint32_t mutedIds[MUTED_MAX];

//Заглушить (unmute = 0) собственный кадр адаптера с этим id или снова пустить. Возвращает 1, 2 - таблица глушения полна
int muteSet(uint32_t id, int unmute) {
	if (id > 0x7FF) {
		return 0;
	}
	for (int k = 0; k < MUTED_MAX; k++) {
		if (mutedIds[k] == id) {
			if (unmute) {
				mutedIds[k] = 0;
			}
			return 1;
		}
	}
	if (unmute) {
		return 1;                                         //кадр и так не заглушён
	}
	for (int k = 0; k < MUTED_MAX; k++) {
		if (mutedIds[k] == 0) {
			mutedIds[k] = id;
			return 1;
		}
	}
	return 2;
}

//Новый режим - значение enum MODE (порядок в нём не тот, что у номеров режима протокола, их переводят вызывающие):
//смена режима забывает циклические кадры и глушение. Возвращает 0 - нет такого режима
int appSetMode(uint32_t newMode) {
	if (newMode > MODE_RAW) {
		return 0;
	}
	//Циклические кадры приложения относятся к прежнему режиму: повторная команда того же режима их не трогает
	if ((enum MODE) newMode != mode) {
		cyclicClear();
		mode = (enum MODE) newMode;
	}
	return 1;
}

void cyclicClear(void) {
	memset(cyclicFrames, 0, sizeof(cyclicFrames));
	memset(mutedIds, 0, sizeof(mutedIds));
}

void cyclicDoWork(void) {
	uint32_t now = HAL_GetTick();
	for (int k = 0; k < CYCLIC_MAX; k++) {
		CyclicFrame *frame = &cyclicFrames[k];
		if (frame->id != 0 && absolute(now - frame->last) >= frame->period && !linkV2BusyOn(frame->id)) {
			//Без условий: приложение само решает, что и когда посылать; пока на этом id идёт сообщение
			//приложения по частям (link_v2.c), кадр подождёт - приборка не приняла бы его в этом сообщении
			sendToCan1Direct(frame->id, 8, frame->data);
			frame->last = now;
		}
	}
}

int cyclicActive(uint32_t id) {
	for (int k = 0; k < CYCLIC_MAX; k++) {
		if (cyclicFrames[k].id == id) {              //id 0 - свободное место - с кадром не совпадает
			return 1;
		}
	}
	return 0;
}

//Заглушен ли приложением собственный кадр адаптера на этом id
int ownFrameMuted(uint32_t id) {
	for (int k = 0; k < MUTED_MAX; k++) {
		if (mutedIds[k] == id) {
			return 1;
		}
	}
	return 0;
}

int appBusyOn(uint32_t id) {
	if (appId == id && (appRemaining == 0 || HAL_GetTick() - appLastFrameAt >= APP_MESSAGE_TIMEOUT_MS)) {
		//Сообщение дошло или приложение замолчало на середине
		appId = 0;
	}
	return appId == id || linkV2BusyOn(id);
}
