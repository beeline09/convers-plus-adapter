/*
 * reverse_channel.h
 *
 *  Created on: Dec 23, 2025
 *      Author: adiga
 */

#ifndef REVERSE_CHANNEL_H
#define REVERSE_CHANNEL_H

#include "main.h"

//Кадр с шины автомобиля: запрос приборки к головному устройству пересылается приложению (протокол v2, событие
//CLUSTER_FRAME). Собственный кадр адаптера (он слышит его с шины тем же id и байтами) не пересылается
void clusterFrameReceived(uint32_t id, const uint8_t data[], uint8_t dlc);

//Кадр ушёл с адаптера на шину автомобиля: его эхо приложению не пересылается
void ownFrameSent(uint32_t id, const uint8_t data[], uint8_t dlc);

//Приложение передаёт на этом id своё сообщение по частям: свои кадры с ним адаптер пока не шлёт
int appBusyOn(uint32_t id);

//Циклический кадр шины автомобиля с точным периодом (id, период мс, 8 байтов). Возвращает 1, 0 - если аргументы
//не годятся, 2 - если таблица кадров полна
int cyclicSet(uint32_t id, uint32_t period, const uint8_t bytes[]);

//Убрать циклический кадр с этим id
void cyclicRemove(uint32_t id);

//Сколько циклических кадров задано
uint8_t cyclicCount(void);

//Забыть все циклические кадры приложения и глушение — при смене режима
void cyclicClear(void);

//Конфигурация магнитолы, которую изображает приложение (адрес as-built и значение): адаптер её только помнит
void asbuiltSet(uint32_t addr, uint32_t value);

//Заглушить (unmute = 0) собственный кадр адаптера с этим id до смены режима или снова пустить.
//Возвращает 1, 2 - таблица глушения полна
int muteSet(uint32_t id, int unmute);

//Новый режим — значение enum MODE; смена режима забывает циклические кадры и глушение. Возвращает 0 - нет такого режима
int appSetMode(uint32_t newMode);

//Отправляет циклические кадры приложения, которым пришёл срок (в любом режиме)
void cyclicDoWork(void);

//Задан ли приложением циклический кадр на этом id: тогда собственный кадр адаптера с ним на шину не уходит
int cyclicActive(uint32_t id);

//Заглушен ли приложением собственный кадр адаптера на этом id
int ownFrameMuted(uint32_t id);

//Кадр приложения, собранный им самим по ISO-TP (SEND_FRAME): пока части идут, свои кадры с этим id не уходят
void appFrameTrack(uint32_t id, const uint8_t bytes[]);

//Поток пункта «Android» мода приборки (0x600…0x602) цел: false — кадр испорчен, на шину не идёт
int modStreamOk(uint32_t id, uint8_t dlc, const uint8_t bytes[]);

#endif
