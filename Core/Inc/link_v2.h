/*
 * link_v2.h
 *
 *  Протокол приложения, версия 2: бинарные кадры вместо текстовых строк (link_v2.c).
 *
 *  Кадр на линии: 0x00, данные в кодировке COBS, 0x00. Раскодированный кадр: тип (1), номер (1), длина
 *  данных (2, младший байт первым), данные, CRC-16/CCITT-FALSE (2, младший байт первым) по всему кадру,
 *  кроме самих байтов CRC. Текстового протокола больше нет: порт (USB, Bluetooth или USART2) отвечает на первый
 *  верный кадр и дальше говорит кадрами.
 *
 *  Created on: Dec 27, 2026
 *      Author: adiga
 */

#ifndef LINK_V2_H
#define LINK_V2_H

#include "main.h"

#define LINK_V2_VERSION 2

//Самые длинные данные в кадре и самый длинный раскодированный кадр: тип, номер, длина (2), данные, CRC (2)
#define LINK_PAYLOAD_MAX 512
#define LINK_FRAME_MAX (4 + LINK_PAYLOAD_MAX + 2)
//Очередь байтов на один выход: два самых длинных кадра
#define LINK_TX_SIZE 1024

/* Типы кадров приложение → адаптер: старший бит в единице */
#define LINK_REQ_HELLO        0x80   // данные: версия приложения текстом; ответ — HELLO
#define LINK_REQ_PING         0x81   // данные возвращаются обратно кадром PONG
#define LINK_REQ_SET_MODE     0x82   // данные: номер режима 0…5 (0 выключено, 1 радио, 2 MP3, 3 Bluetooth, 4 AUX, 5 «сырая магнитола»); меняет режим и забывает циклические кадры
#define LINK_REQ_SET_FRAME    0x83   // данные: id (2), период мс (2), 8 байтов кадра
#define LINK_REQ_CLEAR_FRAME  0x84   // данные: id (2)
#define LINK_REQ_CLEAR_FRAMES 0x85   // забыть все циклические кадры
#define LINK_REQ_MUTE         0x86   // данные: id (2), 1 — заглушить собственный кадр адаптера, 0 — снова пустить
#define LINK_REQ_SEND_FRAME   0x87   // данные: id (2), число байтов (1), байты — кадр на шину автомобиля сейчас
#define LINK_REQ_SEND_MSG     0x88   // данные: id (2), флаги (1), сообщение — адаптер режет его по ISO-TP и ждёт подтверждения потока
#define LINK_REQ_ASBUILT      0x89   // данные: адрес (2), значение (1)
#define LINK_REQ_MODE_CMD     0x8A   // данные: команда (1) и её аргументы — состояние встроенных режимов адаптера, см. LINK_MC_*
#define LINK_REQ_CONFIG       0x8B   // данные: авто-подтверждение (1), STmin (1), пауза после подтверждения мс (1), ожидание подтверждения мс (1), пауза между сообщениями на одном id мс (1; без последнего байта остаётся прежней)

/* Команды MODE_CMD: первый байт данных, за ним аргументы (числа — младшим байтом вперёд, тексты — в UTF-8) */
#define LINK_MC_RADIO_BAND    0x01   // диапазон (1): 0 FM1, 1 FM2, 2 FM3, 3 FM-AST, 4 MW, 5 LW
#define LINK_MC_RADIO_TA      0x02   // режим TA (1): 0 или 1
#define LINK_MC_RADIO_STATION 0x03   // номер сохранённой станции (2)
#define LINK_MC_RADIO_FM      0x04   // частота FM (2): в сотых МГц, 7600…10800
#define LINK_MC_RADIO_AM      0x05   // частота MW/LW (2): в килогерцах, 153…1620
#define LINK_MC_RADIO_RDS     0x06   // текст RDS: без данных — очистить
#define LINK_MC_MP3_TRACK     0x10   // номер трека (2)
#define LINK_MC_MP3_TRACKS    0x11   // всего треков (2)
#define LINK_MC_MP3_TEXT      0x12   // текст из тегов: вид (1: 0 папка, 1 файл, 2 трек, 3 исполнитель, 4 альбом) и текст
#define LINK_MC_MP3_TAGS_CLEAR 0x13  // убрать все тексты из тегов
#define LINK_MC_NAV_ENABLED   0x20   // навигация (1): 0 или 1
#define LINK_MC_NAV_MODE      0x21   // вид расстояния (1): 0 с прогрессом, 1 только расстояние; 2 и 3 — то же в милях
#define LINK_MC_NAV_DISTANCE  0x22   // расстояние до манёвра (2): в сотых километра
#define LINK_MC_NAV_FULL      0x23   // расстояние до цели (2): в десятых километра
#define LINK_MC_NAV_PROGRESS  0x24   // прогресс (1): 0…100
#define LINK_MC_NAV_ARROW     0x25   // стрелка (1): 0…56
#define LINK_MC_NAV_TEXT      0x26   // строка навигации: без данных — очистить
#define LINK_MC_VOLUME_MAIN   0x30   // громкость (1): 0…30 — главный уровень, дальше навигация, телефон, голос, TA
#define LINK_MC_VOLUME_NAV    0x31
#define LINK_MC_VOLUME_PHONE  0x32
#define LINK_MC_VOLUME_VOICE  0x33
#define LINK_MC_VOLUME_TA     0x34

/* Типы кадров адаптер → приложение: номер в кадре — счётчик событий */
#define LINK_HELLO          0x00   // данные: версия протокола (1), версия прошивки (5 знаков), время работы с (4), режим номером, как у строки "M<n>" (1), число циклических кадров (1), возможности (2)
#define LINK_PONG           0x01
#define LINK_ACK            0x02   // данные: номер команды (1), статус (1), подробность (1)
#define LINK_CLUSTER_FRAME  0x03   // данные: метка мс (4), id (2), число байтов (1), 8 байтов — кадр приборки
#define LINK_CLUSTER_MSG    0x04   // данные: метка мс (4), id (2), длина (2), сообщение — целиком собранное сообщение приборки по ISO-TP (0x4CE)
#define LINK_TX_RESULT      0x05   // данные: номер команды (1), статус (1), id (2) — сообщение SEND_MSG ушло или нет
#define LINK_EVENT          0x06   // данные: код (1), a (2), b (2)
#define LINK_KEY            0x07   // данные: код клавиши (1), 1 - нажата / 0 - отпущена: клавиши магнитолы на руле и панели

/* Флаги SEND_MSG */
#define LINK_SEND_NO_FC     0x01   // не ждать подтверждения потока: все части уходят подряд

/* Статусы ACK */
#define LINK_OK             0
#define LINK_BAD_ARGUMENTS  1
#define LINK_TABLE_FULL     2
#define LINK_BUSY           3
#define LINK_UNKNOWN_TYPE   4
#define LINK_BAD_FRAME      5

/* Статусы TX_RESULT */
#define LINK_TX_SENT        0
#define LINK_TX_NO_FC       1      // приборка не подтвердила поток после первого кадра — четыре попытки
#define LINK_TX_NO_FC_LATE  2      // не подтвердила поток после блока частей
#define LINK_TX_OVERFLOW    3      // приборка ответила «переполнение»
#define LINK_TX_ABORTED     4      // снято адаптером (перезапуск сообщения)

/* Коды EVENT */
#define LINK_EV_OUTPUT_DROP 1      // выход не поспел: a — выход (DEBUG_*), b — всего потеряно байтов
#define LINK_EV_RX_ABORT    2      // приём сообщения приборки сорван: a — id

/* Коды клавиш LINK_KEY — как кнопки «Мультимедиа» на левом спице руля */
#define LINK_KEY_VOL_UP     1
#define LINK_KEY_VOL_DOWN   2
#define LINK_KEY_TRACK_NEXT 3
#define LINK_KEY_TRACK_PREV 4
#define LINK_KEY_MODE       5      // кнопка M: пауза/воспроизведение

//Возможности адаптера в HELLO
#define LINK_CAPS_ISOTP     0x0001 // собирает сообщения приборки и передаёт сообщения приложения по частям
#define LINK_CAPS_AUTO_FC   0x0002 // сам отвечает приборке подтверждением потока

//Состояние приёма одного порта: декодер COBS и собираемый кадр
typedef struct {
	uint8_t frame[LINK_FRAME_MAX];
	uint16_t length;             //сколько байтов кадра собрано
	uint8_t overflow;            //кадр длиннее буфера: остаток теряется
	uint8_t code;                //текущий код COBS; 0 - следующий байт и есть код
	uint8_t run;                 //сколько байтов данных осталось в блоке
	uint8_t zeroPending;         //за блоком следует заменённый нуль
} LinkRx;

//Очередь байтов на один выход: пишёт основной цикл, читает передатчик
typedef struct {
	uint8_t data[LINK_TX_SIZE];
	uint16_t written;
	uint16_t read;
	volatile uint16_t sending;   //сколько байтов передатчик читает прямо сейчас
	uint32_t dropped;
} LinkTx;

//Сбрасывает декодер (кадр в сборе теряется)
void linkRxReset(LinkRx *rx);

//Байт данных кадра (не 0)
void linkRxByte(LinkRx *rx, uint8_t byte);

//Пришёл разделитель. Возвращает 1, когда собрался верный кадр: он в rx->frame, длина в rx->length,
//и его надо разобрать до следующего байта (linkRxReset после него)
int linkRxEnd(LinkRx *rx);

//Проверяет кадр, собранный где-то ещё (fw-sim, стенд): длина поля и CRC
int linkFrameOk(const uint8_t *frame, uint16_t length);

//Выходы (DEBUG_*), к которым приложение уже обращалось по v2
uint8_t linkV2Ports(void);

//Очередь выхода (DEBUG_USB, DEBUG_USART1, DEBUG_UART2); 0 — у этого выхода очереди нет
LinkTx *linkV2Output(uint8_t output);

//Сколько байтов ждут в очереди и где начинается непрерывный кусок (не длиннее LINK_TX_SIZE)
uint16_t linkTxPending(LinkTx *tx);
uint8_t *linkTxNext(LinkTx *tx, uint16_t *contiguous);

//Передатчик отправил count байтов с начала очереди
void linkTxConsumed(LinkTx *tx, uint16_t count);

//Очистить очередь (хост ушёл)
void linkTxReset(LinkTx *tx);

//Разбирает кадр приложения, пришедший с порта port (DEBUG_*)
void linkV2Handle(uint8_t port, const uint8_t *frame, uint16_t length);

//Каждый кадр шины автомобиля до всякой другой обработки: подтверждение потока приборки на сообщение
//приложения и её сообщения по 0x4CE, которые собираются и уходят приложению целиком. Ничего не делает без портов v2
void linkV2CanFrame(uint32_t id, const uint8_t data[], uint8_t dlc);

//Кадр приборки уходит приложению событием CLUSTER_FRAME. Вызывается из clusterFrameReceived() после проверки
//собственного эха. Ничего не делает без портов v2
void linkV2Forward(uint32_t id, const uint8_t data[], uint8_t dlc);

//Отправляет сообщение приборке по частям и следит за приёмом её сообщений: каждый проход цикла
void linkV2DoWork(void);

//Передаёт ли адаптер сообщение приложения на этом id: свои кадры с ним на шину не уходят
int linkV2BusyOn(uint32_t id);

//Нажата (down = 1) или отпущена клавиша магнитолы с кодом LINK_KEY_*: уходит приложению событием KEY
void linkV2Key(uint8_t code, uint8_t down);

#endif
