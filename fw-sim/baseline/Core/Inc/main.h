/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.h
  * @brief          : Header for main.c file.
  *                   This file contains the common defines of the application.
  ******************************************************************************
  * @attention
  *
  * <h2><center>&copy; Copyright (c) 2020 STMicroelectronics.
  * All rights reserved.</center></h2>
  *
  * This software component is licensed by ST under BSD 3-Clause license,
  * the "License"; You may not use this file except in compliance with the
  * License. You may obtain a copy of the License at:
  *                        opensource.org/licenses/BSD-3-Clause
  *
  ******************************************************************************
  */
/* USER CODE END Header */

/* Define to prevent recursive inclusion -------------------------------------*/
#ifndef __MAIN_H
#define __MAIN_H

#ifdef __cplusplus
extern "C" {
#endif

/* Includes ------------------------------------------------------------------*/
#include "stm32f4xx_hal.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include <stdio.h>
#include <string.h>

/* USER CODE END Includes */

/* Exported types ------------------------------------------------------------*/
/* USER CODE BEGIN ET */
#define USART_BUFF_SIZE 64
#define ERROR_MESSAGE_MAX_SIZE 256
#define DEBUG_ENABLED 1
/* USER CODE END ET */

/* Exported constants --------------------------------------------------------*/
/* USER CODE BEGIN EC */

/* USER CODE END EC */

/* Exported macro ------------------------------------------------------------*/
/* USER CODE BEGIN EM */
extern enum MODE {
	MODE_RADIO, MODE_MP3, MODE_AUX, MODE_BLUETOOTH, MODE_OFF
} mode;

extern char* COMMAND_ERROR;
extern char errorMessage[ERROR_MESSAGE_MAX_SIZE];
extern uint8_t errorExist;
//extern uint8_t cdc_buffer[2048];
/* USER CODE END EM */

/* Exported functions prototypes ---------------------------------------------*/
void Error_Handler(void);

/* USER CODE BEGIN EFP */
/**
 * Шина CAN1 идет в MM шину автомобиля
 */
extern void sendToCan1(uint32_t packetId, uint8_t dlc, uint8_t aData[]);
/**
 * Шина CAN2 идет в MM шину магнитолы
 */
extern void sendToCan2(uint32_t packetId, uint8_t dlc, uint8_t aData[]);
HAL_StatusTypeDef checkUartData(uint8_t aData[]);

void sendToUart1(char *message, int length);
void sendToUart2(char *message, int length);

extern void cdc_received_data(uint8_t* buff, uint16_t length);
/* USER CODE END EFP */

/* Private defines -----------------------------------------------------------*/
#define D2_Pin GPIO_PIN_6
#define D2_GPIO_Port GPIOA
#define D3_Pin GPIO_PIN_7
#define D3_GPIO_Port GPIOA
#define SPI1_CS_Pin GPIO_PIN_7
#define SPI1_CS_GPIO_Port GPIOB
#define MCP2515_INT_Pin GPIO_PIN_8
#define MCP2515_INT_GPIO_Port GPIOB
#define D4_Pin GPIO_PIN_1
#define D4_GPIO_Port GPIOE
/* USER CODE BEGIN Private defines */



/* USER CODE END Private defines */

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H */
