/*
 * link_v2.c
 *
 *  Протокол приложения, версия 2 (27.12.2026): бинарные кадры вместо текстовых строк. С 28.12.2026 текстового
 *  протокола в прошивке нет: команды встроенных режимов (радио, MP3, навигация, громкости) идут командой MODE_CMD.
 *
 *  Что не менялось в старом протоколе и оттого ломалось по USB, Bluetooth и Wi-Fi:
 *   - строка без контрольной суммы и без подтверждения: потерянная или искажённая команда ничем не выдавала
 *     себя, текст ошибки был один на всё и только внутри пинга;
 *   - сообщение приборке по ISO-TP приложение собирало само из кадров "T" и само выдерживало паузы:
 *     по линии, где кадры приходят пачкой, приборка их роняла, а в подтверждение потока самой приборки
 *     надо было уложиться в 20 мс - по Wi-Fi приложение не успевало;
 *   - таблица циклических кадров жила до смены режима и пустела после перезапуска адаптера незаметно
 *     для приложения, и оно пересылало всё состояние каждые полсекунды.
 *
 *  Здесь: кадр с CRC собирается и проверяется адаптером; события приборки уходят готовыми сообщениями
 *  с меткой времени; сообщение приборке достаточно передать целиком - адаптер режет его по ISO-TP,
 *  дополняет кадры до восьми байтов, ждёт подтверждения потока приборки, повторяет первый кадр, если она
 *  его не подтвердила, и выдерживает паузы между частями; подтверждение потока на сообщения самой приборки
 *  адаптер шлёт сам (CONFIG это отменяет). Каждая команда получает ACK с её номером и кодом ошибки.
 *
 *  Адаптер остаётся транспортом: что показывать и что отвечать приборке, решает приложение.
 *
 *  Каждый порт приложения (USB, Bluetooth на USART1, Arduino на USART2) переходит на v2 с первого верного кадра
 *  и не возвращается к строкам: приложение, которое их шлёт, не получает ни ответа, ни событий.
 *
 *  Created on: Dec 27, 2026
 *      Author: adiga
 */

#include "link_v2.h"
#include "reverse_channel.h"
#include "message_parser.h"
#include <string.h>

#define LINK_FW_VERSION "1.2.0"

/* ---------- настройка от приложения (CONFIG) ---------- */

static struct {
	uint8_t autoFc;      //отвечать приборке подтверждением потока на её сообщения
	uint8_t fcStmin;     //STmin в этом подтверждении
	uint8_t fcGapMs;     //пауза после подтверждения потока приборки до первой части её сообщения
	uint8_t fcWaitMs;    //сколько ждать подтверждения, прежде чем послать первый кадр ещё раз
	uint8_t msgGapMs;    //пауза между двумя сообщениями приложения на одном id: приёмник приборки ещё разбирает предыдущее
} config = { 1, 0x0A, 20, 150, 40 };

#define FC_RETRIES 4             //первый кадр уходит столько раз, пока приборка не подтвердит поток
#define FRAME_GAP_MS 12          //между частями сообщения: приборке нужно не меньше 10 и не больше 50…80 мс
#define ISO_RX_TIMEOUT_MS 1000   //сообщение приборки, у которого так долго не было частей, не соберётся

/* ---------- CRC-16/CCITT-FALSE: полином 0x1021, старт 0xFFFF, без таблицы ---------- */

static uint16_t crcStep(uint16_t crc, const uint8_t *data, uint16_t length) {
	for (uint16_t i = 0; i < length; i++) {
		crc = (uint16_t) (crc ^ (uint16_t) (data[i] << 8));
		for (int bit = 0; bit < 8; bit++) {
			crc = (crc & 0x8000) ? (uint16_t) ((crc << 1) ^ 0x1021) : (uint16_t) (crc << 1);
		}
	}
	return crc;
}

int linkFrameOk(const uint8_t *frame, uint16_t length) {
	if (length < 6 || length > LINK_FRAME_MAX) {
		return 0;
	}
	uint16_t payloadLength = (uint16_t) (frame[2] | (frame[3] << 8));
	if ((uint16_t) (payloadLength + 6) != length) {
		return 0;
	}
	uint16_t crc = crcStep(0xFFFF, frame, (uint16_t) (length - 2));
	return crc == (uint16_t) (frame[length - 2] | (frame[length - 1] << 8));
}

/* ---------- приём: декодер COBS ---------- */

void linkRxReset(LinkRx *rx) {
	rx->code = 0;
	rx->run = 0;
	rx->zeroPending = 0;
	rx->length = 0;
	rx->overflow = 0;
}

static void rxPut(LinkRx *rx, uint8_t byte) {
	if (rx->length < LINK_FRAME_MAX) {
		rx->frame[rx->length] = byte;
		rx->length++;
	} else {
		//Кадр длиннее буфера: остаток теряется, и кадр целиком не годится
		rx->overflow = 1;
	}
}

void linkRxByte(LinkRx *rx, uint8_t byte) {
	if (rx->run == 0) {
		//Блок закончился, и за ним стоял заменённый нуль - раз пришёл следующий код, кадр не кончился
		if (rx->zeroPending) {
			rxPut(rx, 0);
		}
		rx->code = byte;
		rx->run = (uint8_t) (byte - 1);
		rx->zeroPending = byte != 0xFF;
		return;
	}
	rxPut(rx, byte);
	rx->run--;
}

int linkRxEnd(LinkRx *rx) {
	return !rx->overflow && rx->length != 0 && linkFrameOk(rx->frame, rx->length);
}

/* ---------- выходы: порты в режиме v2 и очереди байтов ---------- */

static uint8_t v2Ports = 0;
static uint8_t eventSeq = 0;

static LinkTx usbLink;
static LinkTx uart1Link;
static LinkTx uart2Link;

uint8_t linkV2Ports(void) {
	return v2Ports;
}

LinkTx *linkV2Output(uint8_t output) {
	if (output == DEBUG_USB) {
		return &usbLink;
	}
	if (output == DEBUG_USART1) {
		return &uart1Link;
	}
	if (output == DEBUG_UART2) {
		return &uart2Link;
	}
	return 0;
}

uint16_t linkTxPending(LinkTx *tx) {
	return (uint16_t) (tx->written - tx->read);
}

uint8_t *linkTxNext(LinkTx *tx, uint16_t *contiguous) {
	uint16_t start = tx->read & (LINK_TX_SIZE - 1);
	uint16_t tillEnd = (uint16_t) (LINK_TX_SIZE - start);
	*contiguous = linkTxPending(tx);
	if (*contiguous > tillEnd) {
		*contiguous = tillEnd;
	}
	return tx->data + start;
}

void linkTxConsumed(LinkTx *tx, uint16_t count) {
	tx->read = (uint16_t) (tx->read + count);
}

void linkTxReset(LinkTx *tx) {
	tx->read = tx->written;
	tx->sending = 0;
}

//Кладёт байт в очередь; место проверено заранее, поэтому байт не теряется
static void txPut(LinkTx *tx, uint8_t byte) {
	tx->data[tx->written & (LINK_TX_SIZE - 1)] = byte;
	tx->written++;
}

/**
 * Кадр на выходы из targets, где для него есть место (иначе теряется целиком - обрывок никому не нужен):
 * 0x00, тип, номер события, длина, данные, CRC в кодировке COBS, 0x00. Номер события растёт с каждым кадром:
 * по нему приложение видит потерянные. Выход получает кадры, только пока он в режиме v2
 */
static void sendFrame(uint8_t targets, uint8_t type, const uint8_t *payload, uint16_t length) {
	targets &= v2Ports;
	if (length > LINK_PAYLOAD_MAX || targets == 0) {
		return;
	}
	uint8_t header[4] = { type, eventSeq, (uint8_t) length, (uint8_t) (length >> 8) };
	uint16_t crc = crcStep(crcStep(0xFFFF, header, 4), payload, length);
	uint8_t tail[2] = { (uint8_t) crc, (uint8_t) (crc >> 8) };
	//Два разделителя и коды блоков - по одному на 254 байта данных и ещё один за последним блоком
	uint16_t needed = (uint16_t) (length + 12 + (length + 6) / 254);
	const uint8_t *parts[3] = { header, payload, tail };
	uint16_t lengths[3] = { 4, length, 2 };
	for (int k = 0; k < 3; k++) {
		uint8_t output = k == 0 ? DEBUG_USB : k == 1 ? DEBUG_USART1 : DEBUG_UART2;
		if (!(targets & output)) {
			continue;
		}
		LinkTx *tx = linkV2Output(output);
		if (LINK_TX_SIZE - linkTxPending(tx) < needed) {
			tx->dropped++;
			continue;
		}
		txPut(tx, 0);
		uint8_t code = 1;
		uint16_t codeAt = tx->written;
		txPut(tx, 0);                                     //место кода первого блока
		for (int part = 0; part < 3; part++) {
			for (uint16_t i = 0; i < lengths[part]; i++) {
				uint8_t byte = parts[part][i];
				if (byte == 0) {
					tx->data[codeAt & (LINK_TX_SIZE - 1)] = code;
					codeAt = tx->written;
					txPut(tx, 0);                         //место кода следующего блока
					code = 1;
					continue;
				}
				txPut(tx, byte);
				code++;
				if (code == 0xFF) {
					tx->data[codeAt & (LINK_TX_SIZE - 1)] = code;
					codeAt = tx->written;
					txPut(tx, 0);
					code = 1;
				}
			}
		}
		tx->data[codeAt & (LINK_TX_SIZE - 1)] = code;
		txPut(tx, 0);
	}
	eventSeq++;
}

static void sendAck(uint8_t port, uint8_t seq, uint8_t status, uint8_t detail) {
	uint8_t payload[3] = { seq, status, detail };
	sendFrame(port, LINK_ACK, payload, 3);
}

/* ---------- сообщения приборки по ISO-TP: приём 0x4CE, подтверждение потока на 0x4C6 ---------- */

#define ISO_RX_ID 0x4CE
#define ISO_FC_ID 0x4C6
//Самое длинное сообщение приборки - буфер её канала телефона, 473 байта
#define ISO_RX_MAX 480

typedef struct {
	uint8_t active;
	uint8_t nextSn;
	uint8_t blockLeft;
	uint16_t total;
	uint16_t length;
	uint32_t at;
	uint8_t data[ISO_RX_MAX];
} IsoRx;

static IsoRx isoRx;

static void sendFlowControl(void) {
	uint8_t frame[8] = { 0x30, 0x08, config.fcStmin, 0, 0, 0, 0, 0 };
	sendToCan1Direct(ISO_FC_ID, 8, frame);
}

static void emitMessage(const uint8_t *data, uint16_t length) {
	if (length > LINK_PAYLOAD_MAX - 8) {
		return;
	}
	static uint8_t payload[LINK_PAYLOAD_MAX];
	uint32_t now = HAL_GetTick();
	payload[0] = (uint8_t) now;
	payload[1] = (uint8_t) (now >> 8);
	payload[2] = (uint8_t) (now >> 16);
	payload[3] = (uint8_t) (now >> 24);
	payload[4] = (uint8_t) ISO_RX_ID;
	payload[5] = (uint8_t) (ISO_RX_ID >> 8);
	payload[6] = (uint8_t) length;
	payload[7] = (uint8_t) (length >> 8);
	memcpy(payload + 8, data, length);
	sendFrame(v2Ports, LINK_CLUSTER_MSG, payload, (uint16_t) (length + 8));
}

//Кадр приборки на 0x4CE: одиночный кадр - готовое сообщение, первый кадр - начало сообщения, части - его продолжение
static void isotpReceive(const uint8_t data[], uint8_t dlc) {
	uint8_t pci = (uint8_t) (data[0] >> 4);
	if (dlc < 8) {
		//Кадры приборки всегда по восемь байтов: более короткий - повреждение
		return;
	}
	if (pci == 0) {
		uint16_t length = (uint16_t) (data[0] & 0xF);
		if (length == 0 || length > 7) {
			return;
		}
		isoRx.active = 0;
		emitMessage(data + 1, length);
		return;
	}
	if (pci == 1) {
		uint16_t total = (uint16_t) (((data[0] & 0xF) << 8) | data[1]);
		if (total < 8 || total > ISO_RX_MAX) {
			//Такое сообщение не собрать: приборке отвечают «переполнение», чтобы она не ждала
			uint8_t overflow[8] = { 0x32, 0, 0, 0, 0, 0, 0, 0 };
			sendToCan1Direct(ISO_FC_ID, 8, overflow);
			return;
		}
		isoRx.active = 1;
		isoRx.total = total;
		isoRx.length = 6;
		isoRx.nextSn = 1;
		isoRx.blockLeft = 8;
		isoRx.at = HAL_GetTick();
		memcpy(isoRx.data, data + 2, 6);
		//Приборка шлёт части, только когда подтверждение потока ушло: адаптер шлёт его сразу, а не ждёт приложения
		if (config.autoFc) {
			sendFlowControl();
		}
		return;
	}
	if (pci != 2 || !isoRx.active) {
		return;
	}
	if ((data[0] & 0xF) != isoRx.nextSn) {
		//Часть не по порядку: сообщение испорчено, и приложение узнает об этом событием
		isoRx.active = 0;
		uint8_t event[5] = { LINK_EV_RX_ABORT, (uint8_t) ISO_RX_ID, (uint8_t) (ISO_RX_ID >> 8), 0, 0 };
		sendFrame(v2Ports, LINK_EVENT, event, 5);
		return;
	}
	uint16_t rest = (uint16_t) (isoRx.total - isoRx.length);
	uint16_t take = rest < 7 ? rest : 7;
	memcpy(isoRx.data + isoRx.length, data + 1, take);
	isoRx.length = (uint16_t) (isoRx.length + take);
	isoRx.nextSn = (uint8_t) ((isoRx.nextSn + 1) & 0xF);
	isoRx.at = HAL_GetTick();
	if (isoRx.length >= isoRx.total) {
		isoRx.active = 0;
		emitMessage(isoRx.data, isoRx.total);
	} else if (config.autoFc && --isoRx.blockLeft == 0) {
		//Приборка передаёт блоками по восемь частей и после каждого ждёт подтверждения
		isoRx.blockLeft = 8;
		sendFlowControl();
	}
}

/* ---------- сообщения приложения по ISO-TP: части уходят с паузами, подтверждение потока ждёт адаптер ---------- */

//На каком id приборка подтверждает поток для сообщений этого id
static const uint32_t flowControlPairs[][2] = {
	{ 0x4C1, 0x4C9 }, { 0x4C6, 0x4CE }, { 0x4C7, 0x4CF }, { 0x4B1, 0x4B9 },
	{ 0x4C0, 0x4C8 }, { 0x2B7, 0x2BF }, { 0x2B6, 0x2BE },
};

static uint32_t flowControlId(uint32_t id) {
	for (unsigned k = 0; k < sizeof(flowControlPairs) / sizeof(flowControlPairs[0]); k++) {
		if (flowControlPairs[k][0] == id) {
			return flowControlPairs[k][1];
		}
	}
	return 0;
}

typedef struct {
	uint8_t seq;
	uint8_t flags;
	uint8_t port;               //порт приложения, от которого пришло сообщение: результат уходит ему
	uint16_t id;
	uint16_t fcId;
	uint16_t length;
	uint16_t position;          //сколько байтов сообщения уже ушло
	uint8_t data[LINK_PAYLOAD_MAX];
} TxMessage;

//Сообщения идут по очереди, одно за другим: два в работе и одно ждёт
#define TX_QUEUE_MAX 3
static TxMessage txQueue[TX_QUEUE_MAX];
static uint8_t txHead;
static uint8_t txCount;

enum { TX_IDLE, TX_WAIT_FC, TX_BLOCK };

static struct {
	uint8_t state;
	uint8_t sn;
	uint8_t retries;
	uint8_t blockLeft;          //сколько частей можно послать до следующего подтверждения; 0 - без ограничений
	uint8_t fcReceived;
	uint8_t fcBs;
	uint8_t fcStmin;            //пауза между частями, какую попросила приборка (мс; сотые доли мс считаются как 1 мс)
	uint8_t anyBlock;           //после первого кадра уже уходили части
	uint32_t since;             //с какого момента ждём подтверждения
	uint32_t nextAt;            //когда уходить следующая часть
} tx;
static uint16_t txLastId;      //id сообщения, которое ушло последним, и когда оно закончилось
static uint32_t txLastEndAt;

int linkV2BusyOn(uint32_t id) {
	return tx.state != TX_IDLE && txQueue[txHead].id == id;
}

static void txSendFirst(void) {
	TxMessage *m = &txQueue[txHead];
	uint8_t frame[8] = { (uint8_t) (0x10 | (m->length >> 8)), (uint8_t) m->length };
	memcpy(frame + 2, m->data, 6);
	sendToCan1Direct(m->id, 8, frame);
	m->position = 6;
	tx.sn = 1;
}

static void txFinish(uint8_t status) {
	TxMessage *m = &txQueue[txHead];
	uint8_t payload[5] = { m->seq, status, (uint8_t) m->id, (uint8_t) (m->id >> 8), 0 };
	sendFrame(m->port, LINK_TX_RESULT, payload, 5);
	txLastId = m->id;
	txLastEndAt = HAL_GetTick();
	txHead = (uint8_t) ((txHead + 1) % TX_QUEUE_MAX);
	txCount--;
	tx.state = TX_IDLE;
}

//Пауза между частями сообщения: не меньше FRAME_GAP_MS и не меньше той, что попросила приборка
static uint32_t frameGap(void) {
	return tx.fcStmin < 0x80 && tx.fcStmin > FRAME_GAP_MS ? tx.fcStmin : FRAME_GAP_MS;
}

static void txStart(void) {
	TxMessage *m = &txQueue[txHead];
	tx.retries = 0;
	tx.fcReceived = 0;
	tx.fcStmin = 0;              //паузу между частями назовёт подтверждение потока, пока его нет - наша
	tx.anyBlock = 0;
	if (m->length <= 7) {
		//Одночастное сообщение: длина в младшей тетраде первого байта, за ней данные
		uint8_t frame[8] = { (uint8_t) (m->length & 0xF) };
		memcpy(frame + 1, m->data, m->length);
		sendToCan1Direct(m->id, 8, frame);
		txFinish(LINK_TX_SENT);
		return;
	}
	txSendFirst();
	if (m->fcId == 0 || (m->flags & LINK_SEND_NO_FC)) {
		//Ждать нечего: части уходят подряд с паузами
		tx.blockLeft = 0;
		tx.state = TX_BLOCK;
		tx.nextAt = HAL_GetTick() + FRAME_GAP_MS;
	} else {
		tx.state = TX_WAIT_FC;
		tx.since = HAL_GetTick();
	}
}

static void txDoWork(void) {
	if (tx.state == TX_IDLE) {
		if (txCount == 0) {
			return;
		}
		//Два сообщения подряд на один id: приёмник приборки ещё разбирает предыдущее и роняет первый кадр следующего
		//(на стенде 2026-12-27 списку вызовов нужно не меньше 30 мс), поэтому следующее ждёт msgGapMs
		if (txQueue[txHead].id == txLastId && HAL_GetTick() - txLastEndAt < config.msgGapMs) {
			return;
		}
		txStart();
		return;
	}
	TxMessage *m = &txQueue[txHead];
	uint32_t now = HAL_GetTick();
	if (tx.state == TX_WAIT_FC) {
		if (!tx.fcReceived) {
			if (now - tx.since < config.fcWaitMs) {
				return;
			}
			//Приборка не подтвердила поток: её приёмник уже оставил это сообщение, и оно начинается с первого кадра
			if (++tx.retries > FC_RETRIES) {
				txFinish(tx.anyBlock ? LINK_TX_NO_FC_LATE : LINK_TX_NO_FC);
				return;
			}
			txSendFirst();
			tx.since = now;
			return;
		}
		//Подтверждение пришло: приборка принимает части
		tx.fcReceived = 0;
		tx.blockLeft = tx.fcBs;
		tx.state = TX_BLOCK;
		tx.anyBlock = 1;
		tx.nextAt = now + config.fcGapMs;
		return;
	}
	//TX_BLOCK: части уходят по одной через паузу
	if ((int32_t) (now - tx.nextAt) < 0) {
		return;
	}
	uint8_t frame[8] = { (uint8_t) (0x20 | tx.sn) };
	uint16_t rest = (uint16_t) (m->length - m->position);
	uint16_t take = rest < 7 ? rest : 7;
	memcpy(frame + 1, m->data + m->position, take);
	sendToCan1Direct(m->id, 8, frame);
	m->position = (uint16_t) (m->position + take);
	tx.sn = (uint8_t) ((tx.sn + 1) & 0xF);
	tx.nextAt = now + frameGap();
	if (m->position >= m->length) {
		txFinish(LINK_TX_SENT);
	} else if (tx.blockLeft != 0 && --tx.blockLeft == 0) {
		//Блок закончился: приборка подтверждает поток снова, и только затем принимает части
		tx.state = TX_WAIT_FC;
		tx.since = now;
	}
}

/* ---------- кадры с шины автомобиля ---------- */

//Каждый кадр шины автомобиля до всякой другой обработки. Ничего не делает без портов v2
void linkV2CanFrame(uint32_t id, const uint8_t data[], uint8_t dlc) {
	if (v2Ports == 0) {
		return;
	}
	if (tx.state == TX_WAIT_FC && id == txQueue[txHead].fcId && dlc >= 3 && (data[0] >> 4) == 0x3) {
		//Подтверждение потока приборки на сообщение приложения: старшая тетрада 3, младшая - дальнейшее
		uint8_t flowStatus = (uint8_t) (data[0] & 0xF);
		if (flowStatus == 0) {
			tx.fcBs = data[1];
			tx.fcStmin = data[2];
			tx.fcReceived = 1;
		} else if (flowStatus == 1) {
			//Ещё готовится: ждать дальше
			tx.since = HAL_GetTick();
		} else {
			txFinish(LINK_TX_OVERFLOW);
		}
		return;
	}
	if (id == ISO_RX_ID) {
		isotpReceive(data, dlc);
	}
}

//Кадр приборки: портам v2 он уходит событием
void linkV2Forward(uint32_t id, const uint8_t data[], uint8_t dlc) {
	if (v2Ports == 0 || id == ISO_RX_ID) {
		//0x4CE приложение получает собранным в сообщение (linkV2CanFrame), а не по кадрам
		return;
	}
	uint8_t payload[15];
	uint32_t now = HAL_GetTick();
	payload[0] = (uint8_t) now;
	payload[1] = (uint8_t) (now >> 8);
	payload[2] = (uint8_t) (now >> 16);
	payload[3] = (uint8_t) (now >> 24);
	payload[4] = (uint8_t) id;
	payload[5] = (uint8_t) (id >> 8);
	payload[6] = dlc;
	for (uint8_t i = 0; i < 8; i++) {
		payload[7 + i] = i < dlc ? data[i] : 0;
	}
	sendFrame(v2Ports, LINK_CLUSTER_FRAME, payload, 15);
}

/* ---------- команды приложения ---------- */

//Клавиша магнитолы: уходит всем портам v2 — на какое из приложений ни нажали, в машине кнопка одна
void linkV2Key(uint8_t code, uint8_t down) {
	uint8_t payload[2] = { code, down != 0 };
	sendFrame(v2Ports, LINK_KEY, payload, 2);
}

//Номер режима протокола в значение enum MODE (в нём другой порядок: MODE_OFF = 4, MODE_AUX = 2)
static enum MODE modeOfNumber(uint8_t number) {
	static const enum MODE modes[6] = { MODE_OFF, MODE_RADIO, MODE_MP3, MODE_BLUETOOTH, MODE_AUX, MODE_RAW };
	return number <= 5 ? modes[number] : MODE_RAW;
}

//Режим адаптера номером протокола
static uint8_t modeNumber(void) {
	switch (mode) {
	case MODE_OFF: return 0;
	case MODE_RADIO: return 1;
	case MODE_MP3: return 2;
	case MODE_BLUETOOTH: return 3;
	case MODE_AUX: return 4;
	default: return 5;
	}
}

static void sendHello(uint8_t port) {
	uint8_t payload[14];
	uint32_t uptime = HAL_GetTick() / 1000;
	uint16_t caps = LINK_CAPS_ISOTP | (config.autoFc ? LINK_CAPS_AUTO_FC : 0);
	payload[0] = LINK_V2_VERSION;
	memcpy(payload + 1, LINK_FW_VERSION, 5);
	payload[6] = (uint8_t) uptime;
	payload[7] = (uint8_t) (uptime >> 8);
	payload[8] = (uint8_t) (uptime >> 16);
	payload[9] = (uint8_t) (uptime >> 24);
	payload[10] = modeNumber();
	payload[11] = cyclicCount();
	payload[12] = (uint8_t) caps;
	payload[13] = (uint8_t) (caps >> 8);
	sendFrame(port, LINK_HELLO, payload, 14);
}

static uint16_t read16(const uint8_t *p) {
	return (uint16_t) (p[0] | (p[1] << 8));
}

void linkV2Handle(uint8_t port, const uint8_t *frame, uint16_t length) {
	if (!linkFrameOk(frame, length)) {
		if (length >= 6) {
			sendAck(port, frame[1], LINK_BAD_FRAME, 0);
		}
		return;
	}
	uint8_t type = frame[0];
	uint8_t seq = frame[1];
	if (!(type & 0x80)) {
		//Не команда: события в эту сторону не ходят
		return;
	}
	//С первого верного кадра порт говорит по v2
	v2Ports |= port;
	const uint8_t *p = frame + 4;
	uint16_t payloadLength = (uint16_t) (length - 6);
	uint8_t status = LINK_OK;
	uint8_t detail = 0;
	switch (type) {
	case LINK_REQ_HELLO:
		sendHello(port);
		return;
	case LINK_REQ_PING:
		sendFrame(port, LINK_PONG, p, payloadLength);
		return;
	case LINK_REQ_SET_MODE:
		if (payloadLength != 1 || p[0] > 5 || appSetMode(modeOfNumber(p[0])) == 0) {
			status = LINK_BAD_ARGUMENTS;
		}
		break;
	case LINK_REQ_SET_FRAME: {
		if (payloadLength != 12 || read16(p) > 0x7FF || read16(p) == 0) {
			status = LINK_BAD_ARGUMENTS;
			break;
		}
		int set = cyclicSet(read16(p), read16(p + 2), p + 4);
		status = set == 1 ? LINK_OK : set == 2 ? LINK_TABLE_FULL : LINK_BAD_ARGUMENTS;
		break;
	}
	case LINK_REQ_CLEAR_FRAME:
		if (payloadLength != 2) {
			status = LINK_BAD_ARGUMENTS;
		} else {
			cyclicRemove(read16(p));
		}
		break;
	case LINK_REQ_CLEAR_FRAMES:
		if (payloadLength != 0) {
			status = LINK_BAD_ARGUMENTS;
		} else {
			cyclicClear();
		}
		break;
	case LINK_REQ_MUTE: {
		if (payloadLength != 3 || read16(p) > 0x7FF) {
			status = LINK_BAD_ARGUMENTS;
			break;
		}
		int set = muteSet(read16(p), p[2] == 0);
		status = set == 2 ? LINK_TABLE_FULL : LINK_OK;
		break;
	}
	case LINK_REQ_SEND_FRAME: {
		if (payloadLength < 4 || payloadLength > 11 || p[2] == 0 || read16(p) > 0x7FF) {
			status = LINK_BAD_ARGUMENTS;
			break;
		}
		//Пока сообщение идёт по частям, свои кадры адаптера с этим id не уходят
		appFrameTrack(read16(p), p + 3);
		if (modStreamOk(read16(p), p[2], p + 3))
			sendToCan1Direct(read16(p), p[2], p + 3);
		break;
	}
	case LINK_REQ_SEND_MSG: {
		if (payloadLength < 4 || payloadLength - 3 > LINK_PAYLOAD_MAX || read16(p) > 0x7FF) {
			status = LINK_BAD_ARGUMENTS;
			break;
		}
		if (txCount == TX_QUEUE_MAX) {
			status = LINK_BUSY;
			break;
		}
		TxMessage *m = &txQueue[(txHead + txCount) % TX_QUEUE_MAX];
		m->seq = seq;
		m->flags = p[2];
		m->port = port;
		m->id = read16(p);
		m->fcId = (uint16_t) flowControlId(m->id);
		m->length = (uint16_t) (payloadLength - 3);
		m->position = 0;
		memcpy(m->data, p + 3, m->length);
		txCount++;
		break;
	}
	case LINK_REQ_ASBUILT:
		if (payloadLength != 3 || p[2] > 0xFF) {
			status = LINK_BAD_ARGUMENTS;
		} else {
			asbuiltSet(read16(p), p[2]);
		}
		break;
	case LINK_REQ_MODE_CMD:
		//Состояние встроенных режимов адаптера (радио, MP3, навигация, громкости): message_parser.c
		if (modeCommand(p, payloadLength) != 0) {
			status = LINK_BAD_ARGUMENTS;
			detail = p[0];
		}
		break;
	case LINK_REQ_CONFIG:
		if (payloadLength != 4 && payloadLength != 5) {
			status = LINK_BAD_ARGUMENTS;
		} else {
			config.autoFc = p[0] != 0;
			config.fcStmin = p[1];
			config.fcGapMs = p[2];
			//Ожидание короче 20 мс значит, что первый кадр уйдёт снова раньше подтверждения приборки
			config.fcWaitMs = p[3] < 20 ? 20 : p[3];
			//Пятый байт - пауза между сообщениями на одном id; без него она остаётся прежней
			if (payloadLength == 5) {
				config.msgGapMs = p[4];
			}
		}
		break;
	default:
		status = LINK_UNKNOWN_TYPE;
		break;
	}
	sendAck(port, seq, status, detail);
}

/* ---------- каждый проход цикла ---------- */

void linkV2DoWork(void) {
	txDoWork();
	if (isoRx.active && HAL_GetTick() - isoRx.at >= ISO_RX_TIMEOUT_MS) {
		isoRx.active = 0;
	}
}
