/*
 * main_glue.c — the firmware's main.c with the simulator attached. Compiled once per tree with
 * -DFIRMWARE_MAIN="<tree>/Core/Src/main.c". Everything main.c declares at file level is in scope here,
 * so the two verbatim pieces of it can be included where the simulator needs them.
 */
#include "stm32f4xx_hal.h"
#include "hal_sim.h"

void simHardwareSetup(const SimConfig *config);
void simPassBegin(void);
void simPassEnd(void);
void simTurn(void);

#include FIRMWARE_MAIN

#ifdef MAIN_SIM_EXTRA
#include MAIN_SIM_EXTRA
#endif

/* What main() does once the peripherals are up, USER CODE 2 of main.c */
void simSetup(const SimConfig *config) {
#include "main_init_user.inc"
	simHardwareSetup(config);
	simAttach(&hcan1, &hcan2, &huart1, &huart2);
#include "main_init.inc"
}

/* One turn of the endless loop, USER CODE 3 of main.c, at the price the processor pays for it */
void simPass(void) {
	simTurn();
}

/* The turn itself, without the processor time */
void simLoopBody(void) {
	simPassBegin();
#include "main_loop.inc"
	simPassEnd();
}
