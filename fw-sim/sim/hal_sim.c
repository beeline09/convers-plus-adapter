/*
 * hal_sim.c — the HAL for the computer: everything Core/Src/main.c calls.
 *
 * Time only moves when the firmware waits or transmits: HAL_Delay, a UART transmission, and
 * the CAN frames on the bus. Interrupts are delivered where the hardware would deliver them:
 * while time moves.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <inttypes.h>
#include "stm32f4xx_hal.h"
#include "usb_device.h"
#include "main.h"
#include "hal_sim.h"

GPIO_TypeDef *GPIOA, *GPIOB, *GPIOC, *GPIOD, *GPIOE, *GPIOH, *GPIOG, *GPIOI;

static uint64_t nowUs;
static FILE *trace;
static SimStats stats;
static SimConfig config;
static uint64_t passStartUs;
static IWDG_TypeDef watchdogRegisters;
IWDG_TypeDef *IWDG = &watchdogRegisters;
static uint64_t lastFeedUs, resetMarkUs;

void simWatchdogFrozen(void) {}

uint32_t HAL_GetTick(void) { return (uint32_t) (nowUs / 1000); }
uint64_t simNowUs(void) { return nowUs; }
const SimStats *simStats(void) { return &stats; }

static void logFrame(const char *kind, int bus, uint32_t id, uint8_t dlc, const uint8_t *data) {
	fprintf(trace, "%" PRIu64 " %s %d %03X %u", nowUs, kind, bus + 1, (unsigned) id, dlc);
	for (int i = 0; i < dlc; i++) fprintf(trace, " %02X", data[i]);
	fputc('\n', trace);
}

/* ---------- events scheduled on the virtual time ---------- */

enum { EV_CAN_TX_DONE, EV_UART_TX_DONE, EV_USB_TX_DONE };

typedef struct { int used; uint64_t at; int kind; int bus; int index; } Event;
#define MAX_EVENTS 64
static Event events[MAX_EVENTS];

static void fireEvent(Event e);

static void schedule(uint64_t at, int kind, int bus, int index) {
	for (int i = 0; i < MAX_EVENTS; i++) {
		if (!events[i].used) {
			events[i] = (Event) { 1, at, kind, bus, index };
			return;
		}
	}
	abort();
}

/* Delivers every event due up to the given moment, in order. */
static void runDue(uint64_t until) {
	for (;;) {
		int best = -1;
		for (int i = 0; i < MAX_EVENTS; i++) {
			if (events[i].used && events[i].at <= until && (best < 0 || events[i].at < events[best].at)) best = i;
		}
		if (best < 0) break;
		Event e = events[best];
		events[best].used = 0;
		nowUs = e.at;
		fireEvent(e);
	}
}

void simAdvanceTo(uint64_t until) {
	if (until > nowUs) {
		runDue(until);
		nowUs = until;
	}
}

/* ---------- CAN ---------- */

typedef struct { int used, completionScheduled; uint64_t started, done; uint32_t id; uint8_t dlc; uint8_t data[8]; } Mailbox;
typedef struct { uint32_t id; uint8_t dlc; uint8_t data[8]; } CanFrame;

typedef struct {
	CAN_HandleTypeDef *handle;
	Mailbox mailbox[3];
	uint64_t busFree;
	CanFrame rxFifo[3];     /* the receive FIFO of the bxCAN holds three messages */
	int rxCount;
	int echo, acked;
} CanBus;

static CanBus cans[2];

/* 47 bits around the data and up to 5 % of bit stuffing, at 125 kbit/s */
static uint64_t frameUs(uint8_t dlc) { return (uint64_t) ((47 + 8 * dlc) * 105 / 100) * 1000 / 125; }

/* The interrupt line of the receive FIFO stays active while there are messages, so the handler is entered again */
static void canReceiveInterrupt(int bus) {
	for (int guard = 0; guard < 16 && cans[bus].rxCount > 0; guard++) {
		HAL_CAN_RxFifo0MsgPendingCallback(cans[bus].handle);
	}
}

static void canPushReceived(int bus, uint32_t id, uint8_t dlc, const uint8_t *data) {
	CanBus *c = &cans[bus];
	if (c->rxCount >= 3) {
		stats.canRxLost[bus]++;
		return;
	}
	c->rxFifo[c->rxCount].id = id;
	c->rxFifo[c->rxCount].dlc = dlc;
	memcpy(c->rxFifo[c->rxCount].data, data, 8);
	c->rxCount++;
	logFrame("crx", bus, id, dlc, data);
	canReceiveInterrupt(bus);
}

HAL_StatusTypeDef HAL_CAN_Init(CAN_HandleTypeDef *hcan) { (void) hcan; return HAL_OK; }
HAL_StatusTypeDef HAL_CAN_ConfigFilter(CAN_HandleTypeDef *hcan, CAN_FilterTypeDef *filter) { (void) hcan; (void) filter; return HAL_OK; }
HAL_StatusTypeDef HAL_CAN_Start(CAN_HandleTypeDef *hcan) { (void) hcan; return HAL_OK; }
HAL_StatusTypeDef HAL_CAN_Stop(CAN_HandleTypeDef *hcan) { (void) hcan; return HAL_OK; }
HAL_StatusTypeDef HAL_CAN_Reset(CAN_HandleTypeDef *hcan) { (void) hcan; return HAL_OK; }
HAL_StatusTypeDef HAL_CAN_ActivateNotification(CAN_HandleTypeDef *hcan, uint32_t activeIts) { (void) hcan; (void) activeIts; return HAL_OK; }
uint32_t HAL_CAN_GetError(CAN_HandleTypeDef *hcan) { return hcan->ErrorCode; }

uint32_t HAL_CAN_GetTxMailboxesFreeLevel(CAN_HandleTypeDef *hcan) {
	int free = 0;
	for (int i = 0; i < 3; i++) if (!cans[hcan == cans[1].handle].mailbox[i].used) free++;
	return (uint32_t) free;
}

HAL_StatusTypeDef HAL_CAN_AddTxMessage(CAN_HandleTypeDef *hcan, CAN_TxHeaderTypeDef *header, uint8_t data[], uint32_t *mailbox) {
	int bus = (hcan == cans[1].handle);
	CanBus *c = &cans[bus];
	int free = -1;
	for (int i = 0; i < 3; i++) {
		if (!c->mailbox[i].used) { free = i; break; }
	}
	uint8_t dlc = (uint8_t) (header->DLC > 8 ? 8 : header->DLC);
	if (free < 0) {
		stats.canNoMailbox[bus]++;
		logFrame("cdrop", bus, header->StdId, dlc, data);
		return HAL_ERROR;
	}
	uint64_t start = nowUs > c->busFree ? nowUs : c->busFree;
	c->busFree = start + frameUs(dlc);
	Mailbox *m = &c->mailbox[free];
	m->used = 1;
	m->completionScheduled = 0;
	m->started = start;
	m->done = c->busFree;
	m->id = header->StdId;
	m->dlc = dlc;
	for (int i = 0; i < 8; i++) m->data[i] = data[i];
	*mailbox = (uint32_t) free;
	if (c->acked) {
		m->completionScheduled = 1;
		schedule(m->done, EV_CAN_TX_DONE, bus, free);
	}
	/* Without an acknowledgement the frame stays in its mailbox and is sent again and again */
	return HAL_OK;
}

HAL_StatusTypeDef HAL_CAN_GetRxMessage(CAN_HandleTypeDef *hcan, uint32_t fifo, CAN_RxHeaderTypeDef *header, uint8_t data[]) {
	(void) fifo;
	CanBus *c = &cans[hcan == cans[1].handle];
	if (c->rxCount == 0) return HAL_ERROR;
	CanFrame first = c->rxFifo[0];
	for (int i = 1; i < c->rxCount; i++) c->rxFifo[i - 1] = c->rxFifo[i];
	c->rxCount--;
	memset(header, 0, sizeof *header);
	header->StdId = first.id;
	header->DLC = first.dlc;
	header->IDE = CAN_ID_STD;
	header->RTR = CAN_RTR_DATA;
	memcpy(data, first.data, 8);
	return HAL_OK;
}

void simCanFrame(int bus, uint32_t id, uint8_t dlc, const uint8_t *data) {
	canPushReceived(bus, id, dlc, data);
}

void simBus(int bus, int echo, int acked) {
	cans[bus].echo = echo;
	int wasAcked = cans[bus].acked;
	cans[bus].acked = acked;
	/* The bus answers again: the frames that waited in the mailboxes go out now, one after another */
	uint64_t at = nowUs > cans[bus].busFree ? nowUs : cans[bus].busFree;
	for (int i = 0; i < 3; i++) {
		Mailbox *m = &cans[bus].mailbox[i];
		if (!wasAcked && acked && m->used && !m->completionScheduled) {
			m->completionScheduled = 1;
			schedule(at + frameUs(m->dlc), EV_CAN_TX_DONE, bus, i);
			at += frameUs(m->dlc);
		}
	}
}

/* ---------- UART ---------- */

typedef struct {
	UART_HandleTypeDef *handle;
	uint8_t *rxPointer;
	int rxArmed;
	int txBusy;
	const uint8_t *txPointer;
	uint16_t txLength;
	uint64_t bytesIn, bytesLostIn, bytesOut;
} Uart;

static Uart uarts[2];

/* Ten bits per byte at 115200 baud */
#define BYTE_US 87

HAL_StatusTypeDef HAL_UART_Init(UART_HandleTypeDef *huart) { huart->gState = HAL_UART_STATE_READY; huart->RxState = HAL_UART_STATE_READY; return HAL_OK; }

HAL_StatusTypeDef HAL_UART_Receive_IT(UART_HandleTypeDef *huart, uint8_t *data, uint16_t length) {
	Uart *u = &uarts[huart == uarts[1].handle];
	(void) length;
	u->rxPointer = data;
	u->rxArmed = 1;
	huart->RxState = HAL_UART_STATE_BUSY_RX;
	return HAL_OK;
}

HAL_StatusTypeDef HAL_UART_AbortReceive_IT(UART_HandleTypeDef *huart) {
	Uart *u = &uarts[huart == uarts[1].handle];
	u->rxArmed = 0;
	huart->RxState = HAL_UART_STATE_READY;
	return HAL_OK;
}

/* ---------- what goes to the application: text of the original firmware, frames of protocol v2 ---------- */

typedef struct {
	int started;          /* a frame delimiter was seen on this stream */
	int inFrame;
	uint8_t buf[600];
	uint16_t length;
	uint8_t code, run, zeroPending, overflow;
} OutDecoder;
static OutDecoder outDecoders[3];    /* 0 USB, 1 USART1, 2 USART2 */

static uint16_t outCrc(uint16_t crc, const uint8_t *data, uint16_t length) {
	for (uint16_t i = 0; i < length; i++) {
		crc = (uint16_t) (crc ^ (uint16_t) (data[i] << 8));
		for (int bit = 0; bit < 8; bit++) crc = (crc & 0x8000) ? (uint16_t) ((crc << 1) ^ 0x1021) : (uint16_t) (crc << 1);
	}
	return crc;
}

static void outPut(OutDecoder *d, uint8_t b) {
	if (d->length < sizeof d->buf) d->buf[d->length++] = b; else d->overflow = 1;
}

/* One decoded frame as one line of the trace: the same words the text protocol used where it had them */
static void outFrame(OutDecoder *d, int stream) {
	const char *kind = stream == 0 ? "usbout" : "uout";
	uint16_t n = (uint16_t) (d->length >= 6 ? d->buf[2] | (d->buf[3] << 8) : 0);
	char text[2048];
	int used = 0;
	if (d->overflow || d->length < 6 || (uint16_t) (n + 6) != d->length
			|| outCrc(0xFFFF, d->buf, (uint16_t) (d->length - 2)) != (uint16_t) (d->buf[d->length - 2] | (d->buf[d->length - 1] << 8))) {
		used = snprintf(text, sizeof text, "bad frame, %u bytes", (unsigned) d->length);
	} else {
		const uint8_t *p = d->buf + 4;
		uint16_t id = (uint16_t) (n >= 2 ? p[0] | (p[1] << 8) : 0);
		switch (d->buf[0]) {
		case 0x00:
			used = snprintf(text, sizeof text, "HELLO proto=%u fw=%.*s up=%us mode=%u cyclic=%u caps=%u", p[0], 5, (const char *) p + 1,
				(unsigned) (p[6] | (p[7] << 8) | (p[8] << 16) | ((uint32_t) p[9] << 24)), p[10], p[11], p[12] | (p[13] << 8));
			break;
		case 0x02: {
			static const char * const status[] = { "ok", "bad arguments", "table full", "busy", "unknown type", "bad frame" };
			if (d->buf[5] == 1 && n >= 3 && p[2] != 0) used = snprintf(text, sizeof text, "ACK #%u bad arguments (command %02X)", p[0], p[2]);
			else if (d->buf[5] == 5) used = snprintf(text, sizeof text, "ACK #%u bad frame", p[0]);
			else used = snprintf(text, sizeof text, "ACK #%u %s", p[0], d->buf[5] < 6 ? status[d->buf[5]] : "?");
			break;
		}
		case 0x03: {
			used = snprintf(text, sizeof text, "CH %03X", n >= 6 ? p[4] | (p[5] << 8) : id);
			for (int i = 0; i < 8 && n >= 15 && used < (int) sizeof text - 4; i++) used += snprintf(text + used, sizeof text - used, " %02X", p[7 + i]);
			break;
		}
		case 0x04:
			used = snprintf(text, sizeof text, "MSG %03X", id);
			for (int i = 0; i < n - 8 && used < (int) sizeof text - 4; i++) used += snprintf(text + used, sizeof text - used, " %02X", p[8 + i]);
			break;
		case 0x05: {
			static const char * const status[] = { "sent", "no flow control", "no flow control after a block", "overflow", "aborted" };
			used = snprintf(text, sizeof text, "TX_RESULT #%u %s %03X", p[0], p[1] < 5 ? status[p[1]] : "?", n >= 4 ? p[2] | (p[3] << 8) : 0);
			break;
		}
		case 0x06: used = snprintf(text, sizeof text, "EVENT %u %u %u", p[0], n >= 3 ? p[1] | (p[2] << 8) : 0, n >= 5 ? p[3] | (p[4] << 8) : 0); break;
		case 0x07: {
			static const char *names[] = { "?", "VOL_UP", "VOL_DOWN", "TRACK_NEXT", "TRACK_PREV", "MODE" };
			used = snprintf(text, sizeof text, "KEY %s%s", n >= 1 && p[0] <= 5 ? names[p[0]] : "?", n >= 2 && p[1] ? " down" : " up");
			break;
		}
		default:
			used = snprintf(text, sizeof text, "type %02X", d->buf[0]);
			for (int i = 0; i < n && used < (int) sizeof text - 4; i++) used += snprintf(text + used, sizeof text - used, " %02X", p[i]);
		}
	}
	if (stream == 0) fprintf(trace, "%" PRIu64 " %s %s\n", nowUs, kind, text);
	else fprintf(trace, "%" PRIu64 " %s %d %s\n", nowUs, kind, stream, text);
}

/* Bytes the firmware sent to the application on a stream (0 USB, 1 USART1, 2 USART2). Text without a frame
 * delimiter is written as it is - the original firmware; from the first 0x00 the stream is read as frames */
static void simTraceOut(int stream, const uint8_t *data, uint16_t length) {
	OutDecoder *d = &outDecoders[stream];
	if (!d->started && !memchr(data, 0, length)) {
		if (stream == 0) fprintf(trace, "%" PRIu64 " usbout %.*s\n", nowUs, (int) length, (const char *) data);
		else fprintf(trace, "%" PRIu64 " uout %d %.*s\n", nowUs, stream, (int) length, (const char *) data);
		return;
	}
	for (uint16_t i = 0; i < length; i++) {
		uint8_t b = data[i];
		if (b == 0) {
			if (d->started && d->inFrame && d->length) outFrame(d, stream);
			d->length = 0; d->code = 0; d->run = 0; d->zeroPending = 0; d->overflow = 0;
			d->started = 1; d->inFrame = 1;
			continue;
		}
		if (!d->started) continue;        /* text before the first delimiter of a stream that turned to frames */
		if (d->run == 0) {
			if (d->zeroPending) outPut(d, 0);
			d->code = b; d->run = (uint8_t) (b - 1); d->zeroPending = b != 0xFF;
			continue;
		}
		outPut(d, b);
		d->run--;
	}
}

HAL_StatusTypeDef HAL_UART_Transmit(UART_HandleTypeDef *huart, uint8_t *data, uint16_t length, uint32_t timeout) {
	(void) timeout;
	Uart *u = &uarts[huart == uarts[1].handle];
	/* The firmware waits here until every byte is out */
	simAdvanceTo(nowUs + (uint64_t) length * BYTE_US);
	u->bytesOut += length;
	simTraceOut(huart == uarts[1].handle ? 2 : 1, data, length);
	return HAL_OK;
}

HAL_StatusTypeDef HAL_UART_Transmit_IT(UART_HandleTypeDef *huart, uint8_t *data, uint16_t length) {
	Uart *u = &uarts[huart == uarts[1].handle];
	if (u->txBusy) return HAL_BUSY;
	u->txBusy = 1;
	u->txPointer = data;
	u->txLength = length;
	huart->gState = HAL_UART_STATE_BUSY_RX + 1;
	schedule(nowUs + (uint64_t) length * BYTE_US, EV_UART_TX_DONE, huart == uarts[1].handle, 0);
	return HAL_OK;
}

void simUartBytes(int uart, const uint8_t *data, uint16_t length) {
	Uart *u = &uarts[uart];
	for (uint16_t i = 0; i < length; i++) {
		if (!u->rxArmed) {
			/* Nobody is waiting for the byte: in the hardware the overrun flag is set here */
			u->bytesLostIn++;
			continue;
		}
		*u->rxPointer = data[i];
		u->rxArmed = 0;
		u->handle->RxState = HAL_UART_STATE_READY;
		u->bytesIn++;
		HAL_UART_RxCpltCallback(u->handle);
	}
}

void simUartOverrun(int uart) {
	Uart *u = &uarts[uart];
	/* What HAL_UART_IRQHandler does with an overrun: the reception is ended and never started again */
	u->rxArmed = 0;
	u->handle->RxState = HAL_UART_STATE_READY;
	u->handle->ErrorCode |= HAL_UART_ERROR_ORE;
	HAL_UART_ErrorCallback(u->handle);
}

/* ---------- USB ---------- */

uint8_t CDC_Transmit_FS(uint8_t *Buf, uint16_t Len) {
	if (!config.usbHost) return USBD_FAIL;
	/* The controller reads the buffer by interrupt while the processor goes on; about one
	 * 64-byte packet leaves per frame of the bus, and then the library tells the firmware */
	stats.usbBytesOut += Len;
	simTraceOut(0, Buf, Len);
	schedule(nowUs + (uint64_t) Len * 67 + 100, EV_USB_TX_DONE, 0, 0);
	return USBD_OK;
}

void simUsbPacket(const uint8_t *data, uint16_t length) {
	stats.usbPacketsIn++;
	for (uint16_t offset = 0; offset < length;) {
		uint16_t chunk = length - offset > 64 ? 64 : length - offset;
		cdc_received_data((uint8_t *) (data + offset), chunk);
		offset += chunk;
	}
}

void simUsbHost(int attached) {
	/* Plugging the host in ends with the configuration of the device, and the library tells the firmware */
	int wasAttached = config.usbHost;
	config.usbHost = attached;
	if (attached && !wasAttached) cdc_transmit_complete();
}

/* ---------- the rest of the HAL ---------- */

void HAL_GPIO_Init(GPIO_TypeDef *port, GPIO_InitTypeDef *init) { (void) port; (void) init; }
void HAL_GPIO_WritePin(GPIO_TypeDef *port, uint16_t pin, GPIO_PinState state) { (void) port; (void) pin; (void) state; }
void HAL_GPIO_TogglePin(GPIO_TypeDef *port, uint16_t pin) { (void) port; (void) pin; }
HAL_StatusTypeDef HAL_SPI_Init(SPI_HandleTypeDef *hspi) { (void) hspi; return HAL_OK; }
HAL_StatusTypeDef HAL_RCC_OscConfig(RCC_OscInitTypeDef *init) { (void) init; return HAL_OK; }
HAL_StatusTypeDef HAL_RCC_ClockConfig(RCC_ClkInitTypeDef *init, uint32_t latency) { (void) init; (void) latency; return HAL_OK; }
HAL_StatusTypeDef HAL_Init(void) { return HAL_OK; }

void HAL_Delay(uint32_t delay) {
	/* HAL adds one tick to the wait, and only the tick counter tells it that the time is over */
	uint32_t start = HAL_GetTick();
	simAdvanceTo((uint64_t) (start + delay + 1) * 1000);
}

static const uint32_t adcValues[3] = { 1500, 1480, 3300 };
static int adcIndex;
HAL_StatusTypeDef HAL_ADC_Init(ADC_HandleTypeDef *hadc) { (void) hadc; return HAL_OK; }
HAL_StatusTypeDef HAL_ADC_ConfigChannel(ADC_HandleTypeDef *hadc, ADC_ChannelConfTypeDef *config) { (void) hadc; (void) config; return HAL_OK; }
HAL_StatusTypeDef HAL_ADC_Start_IT(ADC_HandleTypeDef *hadc) { (void) hadc; return HAL_OK; }
HAL_StatusTypeDef HAL_ADCEx_InjectedStart_IT(ADC_HandleTypeDef *hadc) { (void) hadc; return HAL_OK; }
HAL_StatusTypeDef HAL_ADC_Stop(ADC_HandleTypeDef *hadc) { (void) hadc; return HAL_OK; }
HAL_StatusTypeDef HAL_ADC_Start(ADC_HandleTypeDef *hadc) { (void) hadc; adcIndex = 0; return HAL_OK; }
HAL_StatusTypeDef HAL_ADC_PollForConversion(ADC_HandleTypeDef *hadc, uint32_t timeout) { (void) hadc; (void) timeout; simAdvanceTo(nowUs + 30); return HAL_OK; }
uint32_t HAL_ADC_GetValue(ADC_HandleTypeDef *hadc) { (void) hadc; return adcValues[adcIndex++ % 3]; }
HAL_StatusTypeDef HAL_ADCEx_InjectedConfigChannel(ADC_HandleTypeDef *hadc, ADC_InjectionConfTypeDef *config) { (void) hadc; (void) config; return HAL_OK; }
HAL_StatusTypeDef HAL_ADCEx_InjectedStart(ADC_HandleTypeDef *hadc) { (void) hadc; adcIndex = 0; return HAL_OK; }
HAL_StatusTypeDef HAL_ADCEx_InjectedPollForConversion(ADC_HandleTypeDef *hadc, uint32_t timeout) { (void) hadc; (void) timeout; simAdvanceTo(nowUs + 30); return HAL_OK; }
uint32_t HAL_ADCEx_InjectedGetValue(ADC_HandleTypeDef *hadc, uint32_t rank) { (void) hadc; return adcValues[(rank - 1) % 3]; }

/* ---------- events ---------- */

static void fireEvent(Event e) {
	if (e.kind == EV_CAN_TX_DONE) {
		Mailbox *m = &cans[e.bus].mailbox[e.index];
		stats.canTx[e.bus]++;
		logFrame("ctx", e.bus, m->id, m->dlc, m->data);
		m->used = 0;
		if (cans[e.bus].echo) canPushReceived(e.bus, m->id, m->dlc, m->data);
	} else if (e.kind == EV_UART_TX_DONE) {
		Uart *u = &uarts[e.bus];
		u->txBusy = 0;
		u->bytesOut += u->txLength;
		/* The bytes are read from the buffer to the end of the transmission: what is left there is what went out */
		simTraceOut(e.bus + 1, u->txPointer, u->txLength);
		u->handle->gState = HAL_UART_STATE_READY;
		HAL_UART_TxCpltCallback(u->handle);
	} else {
		cdc_transmit_complete();
	}
}

/* ---------- bookkeeping of the turns, for the statistics and the watchdog ---------- */

void simHardwareSetup(const SimConfig *cfg) {
	config = *cfg;
	/* The host is already there when the firmware starts, as on a desk with the cable in */
	if (config.usbHost) cdc_transmit_complete();
	for (int i = 0; i < 2; i++) {
		cans[i].echo = config.echo;
		cans[i].acked = config.acked;
	}
	trace = fopen(config.tracePath, "w");
	if (!trace) abort();
}

void simAttach(CAN_HandleTypeDef *can1, CAN_HandleTypeDef *can2, UART_HandleTypeDef *uart1, UART_HandleTypeDef *uart2) {
	cans[0].handle = can1;
	cans[1].handle = can2;
	uarts[0].handle = uart1;
	uarts[1].handle = uart2;
	/* What MX_USARTx_UART_Init and HAL_UART_Init leave, as the firmware never gets there in the simulator:
	 * the port of each handle, and both ports idle */
	uart1->Instance = USART1;
	uart2->Instance = USART2;
	can1->Instance = CAN1;
	can2->Instance = CAN2;
	uart1->gState = uart2->gState = HAL_UART_STATE_READY;
	uart1->RxState = uart2->RxState = HAL_UART_STATE_READY;
}

static uint32_t cpuPerPassUs = 50;
static uint64_t sleptInPassUs, lastBusyUs;

void simCpuPerPass(uint32_t microseconds) { cpuPerPassUs = microseconds; }

/* The loop turns as fast as the processor lets it: a turn has its price even when it sends nothing */
void simTurn(void) {
	simLoopBody();
	/* The price is added to what the turn already took up, and is part of its longest time too */
	stats.busyUs += cpuPerPassUs;
	if (lastBusyUs + cpuPerPassUs > stats.maxPassUs) stats.maxPassUs = lastBusyUs + cpuPerPassUs;
	uint64_t end = passStartUs + cpuPerPassUs > nowUs ? passStartUs + cpuPerPassUs : nowUs;
	simAdvanceTo(end);
}


/* __WFI(): the processor sleeps until an interrupt comes - an event, or the tick every millisecond */
void simSleep(void) {
	uint64_t wake = (nowUs / 1000 + 1) * 1000;
	for (int i = 0; i < MAX_EVENTS; i++) {
		if (events[i].used && events[i].at < wake) wake = events[i].at;
	}
	if (wake > nowUs) {
		sleptInPassUs += wake - nowUs;
		simAdvanceTo(wake);
	}
}

void simDump(const char *line) {
	fprintf(trace, "%s", line);
}

void simPassBegin(void) {
	passStartUs = nowUs;
	sleptInPassUs = 0;
}

void simPassEnd(void) {
	uint64_t duration = nowUs - passStartUs;
	/* The time asleep in __WFI() is not the processor's work */
	uint64_t busy = duration > sleptInPassUs ? duration - sleptInPassUs : 0;
	lastBusyUs = busy;
	stats.passes++;
	stats.busyUs += busy;
	stats.sleepUs += sleptInPassUs;
	if (busy > stats.maxPassUs) stats.maxPassUs = busy;
	/* The watchdog is fed by writing the reload key; a turn longer than the timeout would reset the device */
	if (watchdogRegisters.KR == 0xAAAA) {
		stats.watchdogFeeds++;
		lastFeedUs = nowUs;
	} else {
		stats.watchdogMisses++;
	}
	watchdogRegisters.KR = 0;
	/* The prescaler register is set only by the firmware that started the watchdog */
	if (watchdogRegisters.PR != 0 && lastFeedUs && nowUs - lastFeedUs > 4000000 && nowUs - resetMarkUs >= 1000000) {
		stats.watchdogResets++;
		resetMarkUs = nowUs;
		fprintf(trace, "%" PRIu64 " WATCHDOG RESET\n", nowUs);
	}
}

/* ---------- what the HAL declares __weak: empty unless the firmware defines it ---------- */

__attribute__((weak)) void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart) { (void) huart; }
__attribute__((weak)) void HAL_UART_TxCpltCallback(UART_HandleTypeDef *huart) { (void) huart; }
__attribute__((weak)) void HAL_CAN_ErrorCallback(CAN_HandleTypeDef *hcan) { (void) hcan; }
__attribute__((weak)) void HAL_CAN_RxFifo1MsgPendingCallback(CAN_HandleTypeDef *hcan) { (void) hcan; }
__attribute__((weak)) void cdc_transmit_complete(void) {}
__attribute__((weak)) void simDumpState(const char *label) { (void) label; }
__attribute__((weak)) void simExtraDump(void) {}
void MX_USB_DEVICE_Init(void) {}
