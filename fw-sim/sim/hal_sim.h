/*
 * hal_sim.h — the simulator of the STM32F407 on a computer: virtual time, three CAN mailboxes,
 * the receive FIFO of a CAN bus, UART reception by interrupt, USB packets.
 */
#ifndef HAL_SIM_H
#define HAL_SIM_H

#include <stdint.h>

typedef struct {
	int echo;       /* the CAN controller receives the frames it transmits itself */
	int acked;      /* there is somebody on the bus who acknowledges */
	int usbHost;    /* a computer or a telephone is attached to USB */
	const char *tracePath;
} SimConfig;

typedef struct {
	uint64_t passes;      /* turns of the main loop */
	uint64_t busyUs, sleepUs;      /* time the main loop spent inside its turns */
	uint64_t maxPassUs;   /* the longest turn */
	uint64_t canTx[2];    /* frames that reached the bus */
	uint64_t canNoMailbox[2];  /* frames refused: all three mailboxes busy */
	uint64_t canRxLost[2];     /* frames the receive FIFO could not keep */
	uint64_t uartBytesIn[2], uartBytesLostIn[2], uartBytesOut[2];
	uint64_t usbPacketsIn, usbBytesOut;
	uint64_t watchdogFeeds, watchdogMisses, watchdogResets;
} SimStats;

void simAttach(CAN_HandleTypeDef *can1, CAN_HandleTypeDef *can2, UART_HandleTypeDef *uart1, UART_HandleTypeDef *uart2);
void simDump(const char *line);
/* The processor time of one turn of the loop that sends nothing, in microseconds. */
void simCpuPerPass(uint32_t microseconds);
void simPass(void);
void simLoopBody(void);
void simAdvanceTo(uint64_t microseconds);
uint64_t simNowUs(void);
const SimStats *simStats(void);

/* A USB packet as the library hands it to CDC_Receive_FS: in chunks of at most 64 bytes. */
void simUsbPacket(const uint8_t *data, uint16_t length);
/* Bytes on the RX line of a UART, one interrupt per byte. */
void simUartBytes(int uart, const uint8_t *data, uint16_t length);
/* An overrun error: the HAL stops the reception and calls HAL_UART_ErrorCallback. */
void simUartOverrun(int uart);
/* A frame of another node on the bus, received right now. */
void simCanFrame(int bus, uint32_t id, uint8_t dlc, const uint8_t *data);
void simBus(int bus, int echo, int acked);
void simUsbHost(int attached);

#endif
void simSleep(void);
