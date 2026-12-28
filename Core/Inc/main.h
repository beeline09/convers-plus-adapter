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
//Самый длинный текст, который кодируется в символы приборки: теги MP3, RDS, строка навигации (message_parser.c)
#define USART_BUFF_SIZE 64

//Порты приложения (протокол v2, link_v2.c): Arduino на USART2, USB, Bluetooth на USART1
#define DEBUG_UART2 1
#define DEBUG_USB 2
#define DEBUG_USART1 4
/* USER CODE END ET */

/* Exported constants --------------------------------------------------------*/
/* USER CODE BEGIN EC */

/* USER CODE END EC */

/* Exported macro ------------------------------------------------------------*/
/* USER CODE BEGIN EM */
extern enum MODE {
	MODE_RADIO, MODE_MP3, MODE_AUX, MODE_BLUETOOTH, MODE_OFF,
	//«Сырая магнитола» (номер режима 5): адаптер сам не шлёт на шину автомобиля ничего, кроме циклических кадров,
	//заданных приложением (reverse_channel.c), и его же разовых кадров (SEND_FRAME)
	MODE_RAW
} mode;

/* USER CODE END EM */

/* Exported functions prototypes ---------------------------------------------*/
void Error_Handler(void);

/* USER CODE BEGIN EFP */
/**
 * Шина CAN1 идет в MM шину автомобиля
 */
extern void sendToCan1(uint32_t packetId, uint8_t dlc, const uint8_t aData[]);
//Кадр на шину автомобиля без условий: для приложения (reverse_channel.c)
extern void sendToCan1Direct(uint32_t packetId, uint8_t dlc, const uint8_t aData[]);
//Байт 0 кадра 2E4 — один для всех, кто его шлёт (main.c, mp3_worker.c, aux_worker.c): биты 6…7 равны 2, пока приборка ведёт
//к цели, и 3, когда навигация выключена. Приборка по им решает, белый ли пункт «Отм.проводн.» в её меню навигации: раньше в
//режиме MP3 уходили то 0x80 из main.c, то 0xC0 из mp3_worker.c, и пункт мигал (27.12.2026)
extern uint8_t naviSourceState(void);
/**
 * Шина CAN2 идет в MM шину магнитолы
 */
extern void sendToCan2(uint32_t packetId, uint8_t dlc, const uint8_t aData[]);
extern void cdc_received_data(uint8_t* buff, uint16_t length);
//Одна передача в USB; буфер должен оставаться нетронутым до cdc_transmit_complete()
extern uint8_t CDC_Transmit_FS(uint8_t* Buf, uint16_t Len);
//Вызывается из прерывания USB, когда передача закончилась
extern void cdc_transmit_complete(void);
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
