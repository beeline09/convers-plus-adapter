/* USER CODE BEGIN Header */
/**
 ******************************************************************************
 * @file           : main.c
 * @brief          : Main program body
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
/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "usb_device.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <malloc.h>
#include <inttypes.h>
#include <wchar.h>
#include <locale.h>
#include "defs.h"
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */
/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
ADC_HandleTypeDef hadc1;

CAN_HandleTypeDef hcan1;
CAN_HandleTypeDef hcan2;

SPI_HandleTypeDef hspi1;

UART_HandleTypeDef huart1;
UART_HandleTypeDef huart2;

/* USER CODE BEGIN PV */
CAN_FilterTypeDef sFilterConfig1Can1;
CAN_RxHeaderTypeDef can1RxHeader;
CAN_FilterTypeDef sFilterConfig1Can2;
CAN_RxHeaderTypeDef can2RxHeader;

CAN_TxHeaderTypeDef can1TxHeader;
CAN_TxHeaderTypeDef can2TxHeader;

//uint8_t tx_buff[] = {0,1,2,3,4,5,6,7,8,9};
//uint8_t rx_buff[10];

char errorMessage[ERROR_MESSAGE_MAX_SIZE] = { 0, };
uint8_t errorExist = 0;

uint8_t rx_index_usart1 = 0;
uint8_t rx_data_usart1;
uint8_t rx_temp_buffer_usart1[USART_BUFF_SIZE] = { 0, };
uint8_t rx_real_data_buffer_usart1[USART_BUFF_SIZE] = { 0, };
uint8_t rx_usart1_data_received = 0;

uint8_t rx_index_usart2 = 0;
uint8_t rx_data_usart2;
uint8_t rx_temp_buffer_usart2[USART_BUFF_SIZE] = { 0, };
uint8_t rx_real_data_buffer_usart2[USART_BUFF_SIZE] = { 0, };
uint8_t rx_usart2_data_received = 0;

uint32_t txMailBox = CAN_TX_MAILBOX0;

uint16_t ADC_DataTemp = 0;
uint16_t ADC_DataBat = 0;
uint16_t ADC_DataVref = 0;
float VDD = 0.0;
float VBat = 0.0;

float cpuTemp = 0.0;
//float batLevel = 0.0;

uint32_t can1Id = 0x000;
uint8_t can1Dlc = 0;
uint8_t can1Data[8];
uint32_t can2Id = 0x000;
uint8_t can2Dlc = 0;
uint8_t can2Data[8];

uint32_t lastPing = 0;

uint32_t lastSendPing = 0;

uint8_t cdc_buffer[2048] = { 0, };
char *COMMAND_ERROR = "COMMAND_ERROR";
enum MODE mode = MODE_OFF;

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_CAN1_Init(void);
static void MX_CAN2_Init(void);
static void MX_SPI1_Init(void);
static void MX_USART1_UART_Init(void);
static void MX_USART2_UART_Init(void);
static void MX_ADC1_Init(void);
/* USER CODE BEGIN PFP */
static void log1(char *message);

const char *hVersion = "1.0.0";
const char *bVersion = "1.0.0";
const char *bDecription = "WithParkTranslation";

void printPing(void) {

	if (absolute(HAL_GetTick() - lastSendPing) >= 2000) {

		char arr[256] = { 0, };
		if (DEBUG_ENABLED == 1) {
			sprintf(arr,
					"{\"SystemHealth\":{\"CpuTemp\":%d,\"BatLevel\":%d,\"VddLevel\":%d,\"Uptime\":%d}, \"BoardInfo\":{\"HardwareVersion\":\"%s\", \"SoftwareVersion\":\"%s\", \"Desription\":\"%s\"}}\r\n",
					(int) cpuTemp, (int) (VBat * 1000.0), (int) (VDD * 1000.0),
					HAL_GetTick() / 1000, hVersion, bVersion, bDecription);
		} else {
			sprintf(arr,
					"{\"SystemHealth\":{\"CpuTemp\":%d,\"Uptime\":%d}, \"BoardInfo\":{\"HardwareVersion\":\"%s\", \"SoftwareVersion\":\"%s\", \"Desription\":\"%s\"}}\r\n",
					(int) cpuTemp, HAL_GetTick() / 1000, hVersion, bVersion,
					bDecription);
		}

		int counter = 0;
		for (int i = 0; i < 256; i++) {
			if (arr[i] != 0) {
				counter++;
			}
		}

		sendToUart2(arr, counter);
		sendToUart2("\r\n", 2);
		lastSendPing = HAL_GetTick();
	} else if (errorExist == 1) {
		char arr[350] = { 0, };

		if (DEBUG_ENABLED == 1) {
			sprintf(arr,
					"{\"SystemHealth\":{\"CpuTemp\":%d,\"BatLevel\":%d,\"VddLevel\":%d,\"Uptime\":%d}, \"BoardInfo\":{\"HardwareVersion\":\"%s\", \"SoftwareVersion\":\"%s\", \"Desription\":\"%s\"}, \"error\":\"%s\"}\r\n",
					(int) cpuTemp, (int) (VBat * 1000.0), (int) (VDD * 1000.0),
					HAL_GetTick() / 1000, hVersion, bVersion, bDecription,
					errorMessage);
		} else {
			sprintf(arr,
					"{\"SystemHealth\":{\"CpuTemp\":%d,\"Uptime\":%d}, \"BoardInfo\":{\"HardwareVersion\":\"%s\", \"SoftwareVersion\":\"%s\", \"Desription\":\"%s\"}, \"error\":\"%s\"}\r\n",
					(int) cpuTemp, HAL_GetTick() / 1000, hVersion, bVersion,
					bDecription, errorMessage);
		}

		errorExist = 0;
		for (int i = 0; i < ERROR_MESSAGE_MAX_SIZE; i++) {
			errorMessage[i] = 0;
		}

		int counter = 0;
		for (int i = 0; i < 350; i++) {
			if (arr[i] != 0) {
				counter++;
			}
		}

		sendToUart2(arr, counter);
		sendToUart2("\r\n", 2);
		lastSendPing = HAL_GetTick();
	}
}

/**
 * Парсим данные, которые пришли от Arduino<->MCP2515 адаптера
 * DEPRECATED! Убрал ардуину и подключил напрямую через  SPI
 *
 */
void parseUsart2Message() {
	if (rx_usart2_data_received == 1) {

		int propusk = 0;

		for (int i = 0; i < USART_BUFF_SIZE; i++) {
			if ((char) rx_temp_buffer_usart2[i] != '\r'
					&& (char) rx_temp_buffer_usart2[i] != '\n'
					&& (char) rx_temp_buffer_usart2[i] != '\000') {
				rx_real_data_buffer_usart2[i - propusk] =
						rx_temp_buffer_usart2[i];
			} else {
				propusk++;
			}
		}

		if (propusk > 0) {
			for (int i = USART_BUFF_SIZE - 1; i >= USART_BUFF_SIZE - propusk;
					i--) {
				rx_real_data_buffer_usart2[i] = 0;
			}
		}

		rx_index_usart2 = 0;
		if (checkBufferEmpty(rx_real_data_buffer_usart2,
				sizeof(rx_real_data_buffer_usart2)) == HAL_OK) {

			int newSize = 0;
			while (newSize < USART_BUFF_SIZE
					&& rx_real_data_buffer_usart2[newSize] != 0) {
				newSize++;
			}

			if (newSize > 0) {
				uint8_t realMessage[newSize];
				for (int i = 0; i < newSize; i++) {
					realMessage[i] = rx_real_data_buffer_usart2[i];
				}

				//Теперь работаем с реальными данными. Надо парсить
				parseCommand(realMessage, newSize);

				/*//А теперь работаем с реальными данными
				 //Проверяем если это наши реальные данные
				 if (newSize > 2 && realMessage[0] == 't'
				 && realMessage[1] != 't') {

				 char str_id[4];
				 for (int i = 1; i < 4; i++) {
				 str_id[i - 1] = realMessage[i];
				 }
				 str_id[3] = 0;

				 char cDlc[1];
				 cDlc[0] = realMessage[4];

				 int can_id = (int) strtol(str_id, NULL, 16);
				 int can_dlc = (int) strtol(cDlc, NULL, 10);

				 if (can_id > 0 && can_dlc > 0) {
				 uint8_t can_data[can_dlc];
				 for (int i = 0; i < can_dlc; i++) {
				 char bt[2];
				 bt[0] = realMessage[(i * 2) + 5];
				 bt[1] = realMessage[(i * 2) + 6];
				 can_data[i] = (int) strtol(bt, NULL, 16);
				 }

				 int crc_start = can_dlc * 2 + 5;
				 if (crc_start < newSize + 1) {
				 int crc_size = newSize - (crc_start + 1);
				 char crc[crc_size];
				 for (int i = 0; i < crc_size; i++) {
				 crc[i] = realMessage[i + crc_start + 1];
				 }

				 int cs = (int) strtol(crc, NULL, 10);

				 if (cs > 0) {
				 long check_summ = can_id;
				 check_summ += can_dlc;
				 for (int i = 0; i < can_dlc; i++) {
				 check_summ += can_data[i];
				 }

				 if (cs == check_summ) {
				 //ура!!! Мы получили 100% достверные данные!!!
				 HAL_GPIO_TogglePin(D4_GPIO_Port,
				 D4_Pin);
				 sendToCan2(can_id, can_dlc, can_data);
				 }
				 }
				 }
				 }
				 }*/

			}
		}

		rx_usart2_data_received = 0;
	}
}

/**
 * Парсим команды приложения - с Bluetooth адаптера (USART1) и по USB.
 * Строку собирает commandByteReceived()
 */
void parseUsart1Message() {

	if (rx_usart1_data_received == 1) {

		int propusk = 0;

		for (int i = 0; i < USART_BUFF_SIZE; i++) {
			if ((char) rx_temp_buffer_usart1[i] != 10
					&& (char) rx_temp_buffer_usart1[i] != 13
					&& (char) rx_temp_buffer_usart1[i] != 0) {
				rx_real_data_buffer_usart1[i - propusk] =
						rx_temp_buffer_usart1[i];
			} else {
				propusk++;
			}
		}

		if (propusk > 0) {
			for (int i = USART_BUFF_SIZE - 1; i >= USART_BUFF_SIZE - propusk;
					i--) {
				rx_real_data_buffer_usart1[i] = 0;
			}
		}

		if (checkBufferEmpty(rx_real_data_buffer_usart1,
				sizeof(rx_real_data_buffer_usart2)) == HAL_OK) {

			int newSize = 0;
			while (newSize < USART_BUFF_SIZE
					&& rx_real_data_buffer_usart1[newSize] != 0) {
				newSize++;
			}

			if (newSize > 0) {
				uint8_t realMessage[newSize];
				for (int i = 0; i < newSize; i++) {
					realMessage[i] = rx_real_data_buffer_usart1[i];
				}

				//Теперь работаем с реальными данными. Надо парсить
				parseCommand(realMessage, sizeof(realMessage));
				lastPing = HAL_GetTick();
			}
		}
		rx_index_usart1 = 0;
		rx_usart1_data_received = 0;
	}

}

/**
 * Основная функция, которая будет задавать режим и прочее
 */

/**
 * Проверяем есть-ли сообщение в CAN1
 * Если есть, то передаем его в магнтолу
 * Вообще, все, что приходит из CAN1 передается сразу в CAN2 - в ГУ.
 */
void checkCan1Message() {
	if (can1Id > 0x000) {
		HAL_GPIO_TogglePin(D2_GPIO_Port, D2_Pin);
		sendToCan2(can1Id, can1Dlc, can1Data);
		can1Id = 0x000;
	}
}

/**
 * Проверяем, есть-ли сообщение к CAN2 (ГУ)
 * ловим айди 2E3 и смотрим выключена магнитола или нет
 * Все остальное должно управляться логикой
 * Если нет пинга от приложения в ГУ, то надо пробрасывать все
 * иначе, обрабатываем пакет - определяем включена магнитола или нет.
 */
void checkCan2Message() {
	if (can2Id > 0x000) {
		HAL_GPIO_TogglePin(D3_GPIO_Port, D3_Pin);
		if (DEBUG_ENABLED) {
//			HAL_UART_Transmit(&huart2, "Can2DataReceived\r\n",
//					strlen("Can2DataReceived\r\n"), 1000);
		}

		//Если еще не было команд от ГУ в течение 10 сек
		if (lastPing == 0 || HAL_GetTick() - lastPing > 1000 * 10) {
			//Если получены реальные данные, то отправляем их в КАН1

//			sendToCan1(can2Id, can2Dlc, can2Data);

		}
		can2Id = 0x000;
	}

}
/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{
  /* USER CODE BEGIN 1 */
	setlocale(LC_ALL, "UTF-8");
  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_CAN1_Init();
  MX_CAN2_Init();
  MX_SPI1_Init();
  MX_USART1_UART_Init();
  MX_USART2_UART_Init();
  MX_ADC1_Init();
  MX_USB_DEVICE_Init();
  /* USER CODE BEGIN 2 */

	HAL_GPIO_TogglePin(D2_GPIO_Port, D2_Pin);
	HAL_GPIO_TogglePin(D3_GPIO_Port, D3_Pin);
	HAL_GPIO_TogglePin(D4_GPIO_Port, D4_Pin);
	HAL_Delay(100);
	HAL_GPIO_TogglePin(D2_GPIO_Port, D2_Pin);
	HAL_Delay(100);
	HAL_GPIO_TogglePin(D3_GPIO_Port, D3_Pin);
	HAL_Delay(100);
	HAL_GPIO_TogglePin(D4_GPIO_Port, D4_Pin);

	HAL_UART_Receive_IT(&huart1, &rx_data_usart1, 1);
	HAL_UART_Receive_IT(&huart2, &rx_data_usart2, 1);

	HAL_ADC_Start_IT(&hadc1);
	HAL_ADCEx_InjectedStart_IT(&hadc1);

  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */

	//HAL_UART_Transmit(&huart1, "Hello!\r\n", sizeof("Hello!\r\n"), 1000);
	while (1) {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */

		printPing();

		checkCan1Message();
		checkCan2Message();
//		checkMode();
		parseUsart2Message();
		parseUsart1Message();

//Если пинг от устройства получен, значит отрабатываем логику. Иначе отработает код из checkCan2Message()
//		if (!(lastPing == 0 || HAL_GetTick() - lastPing > 1000 * 10)) {
		volumesDoWork();
		int isOff = 0;
		if (mode == MODE_MP3) {
			mp3DoWork();
		} else if (mode == MODE_AUX) {
			auxDoWork();
		} else if (mode == MODE_BLUETOOTH) {
			//Пока замещаем аухом, потом сделаю либо режим блютуз, либо ipod
			auxDoWork();
		} else if (mode == MODE_OFF) {
			isOff = 1;
		} else if (mode == MODE_RADIO) {
			radioDoWork();
		}

		mainDoWork(isOff);

		naviDoWork();
//		}

		uint8_t usbBuff[512] = { 0, };

	}
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Configure the main internal regulator output voltage
  */
  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);
  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_ON;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLM = 4;
  RCC_OscInitStruct.PLL.PLLN = 168;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV2;
  RCC_OscInitStruct.PLL.PLLQ = 7;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }
  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV4;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV4;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_5) != HAL_OK)
  {
    Error_Handler();
  }
}

/**
  * @brief ADC1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_ADC1_Init(void)
{

  /* USER CODE BEGIN ADC1_Init 0 */

  /* USER CODE END ADC1_Init 0 */

  ADC_ChannelConfTypeDef sConfig = {0};
  ADC_InjectionConfTypeDef sConfigInjected = {0};

  /* USER CODE BEGIN ADC1_Init 1 */

  /* USER CODE END ADC1_Init 1 */
  /** Configure the global features of the ADC (Clock, Resolution, Data Alignment and number of conversion)
  */
  hadc1.Instance = ADC1;
  hadc1.Init.ClockPrescaler = ADC_CLOCK_SYNC_PCLK_DIV8;
  hadc1.Init.Resolution = ADC_RESOLUTION_12B;
  hadc1.Init.ScanConvMode = ENABLE;
  hadc1.Init.ContinuousConvMode = ENABLE;
  hadc1.Init.DiscontinuousConvMode = DISABLE;
  hadc1.Init.ExternalTrigConvEdge = ADC_EXTERNALTRIGCONVEDGE_NONE;
  hadc1.Init.ExternalTrigConv = ADC_SOFTWARE_START;
  hadc1.Init.DataAlign = ADC_DATAALIGN_RIGHT;
  hadc1.Init.NbrOfConversion = 3;
  hadc1.Init.DMAContinuousRequests = DISABLE;
  hadc1.Init.EOCSelection = ADC_EOC_SINGLE_CONV;
  if (HAL_ADC_Init(&hadc1) != HAL_OK)
  {
    Error_Handler();
  }
  /** Configure for the selected ADC regular channel its corresponding rank in the sequencer and its sample time.
  */
  sConfig.Channel = ADC_CHANNEL_TEMPSENSOR;
  sConfig.Rank = 1;
  sConfig.SamplingTime = ADC_SAMPLETIME_3CYCLES;
  if (HAL_ADC_ConfigChannel(&hadc1, &sConfig) != HAL_OK)
  {
    Error_Handler();
  }
  /** Configure for the selected ADC regular channel its corresponding rank in the sequencer and its sample time.
  */
  sConfig.Rank = 2;
  if (HAL_ADC_ConfigChannel(&hadc1, &sConfig) != HAL_OK)
  {
    Error_Handler();
  }
  /** Configure for the selected ADC regular channel its corresponding rank in the sequencer and its sample time.
  */
  sConfig.Rank = 3;
  if (HAL_ADC_ConfigChannel(&hadc1, &sConfig) != HAL_OK)
  {
    Error_Handler();
  }
  /** Configures for the selected ADC injected channel its corresponding rank in the sequencer and its sample time
  */
  sConfigInjected.InjectedChannel = ADC_CHANNEL_VREFINT;
  sConfigInjected.InjectedRank = 1;
  sConfigInjected.InjectedNbrOfConversion = 3;
  sConfigInjected.InjectedSamplingTime = ADC_SAMPLETIME_3CYCLES;
  sConfigInjected.ExternalTrigInjecConvEdge = ADC_EXTERNALTRIGINJECCONVEDGE_NONE;
  sConfigInjected.ExternalTrigInjecConv = ADC_INJECTED_SOFTWARE_START;
  sConfigInjected.AutoInjectedConv = ENABLE;
  sConfigInjected.InjectedDiscontinuousConvMode = DISABLE;
  sConfigInjected.InjectedOffset = 0;
  if (HAL_ADCEx_InjectedConfigChannel(&hadc1, &sConfigInjected) != HAL_OK)
  {
    Error_Handler();
  }
  /** Configures for the selected ADC injected channel its corresponding rank in the sequencer and its sample time
  */
  sConfigInjected.InjectedRank = 2;
  if (HAL_ADCEx_InjectedConfigChannel(&hadc1, &sConfigInjected) != HAL_OK)
  {
    Error_Handler();
  }
  /** Configures for the selected ADC injected channel its corresponding rank in the sequencer and its sample time
  */
  sConfigInjected.InjectedRank = 3;
  if (HAL_ADCEx_InjectedConfigChannel(&hadc1, &sConfigInjected) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN ADC1_Init 2 */

  /* USER CODE END ADC1_Init 2 */

}

/**
  * @brief CAN1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_CAN1_Init(void)
{

  /* USER CODE BEGIN CAN1_Init 0 */

  /* USER CODE END CAN1_Init 0 */

  /* USER CODE BEGIN CAN1_Init 1 */

  /* USER CODE END CAN1_Init 1 */
  hcan1.Instance = CAN1;
  hcan1.Init.Prescaler = 21;
  hcan1.Init.Mode = CAN_MODE_NORMAL;
  hcan1.Init.SyncJumpWidth = CAN_SJW_1TQ;
  hcan1.Init.TimeSeg1 = CAN_BS1_13TQ;
  hcan1.Init.TimeSeg2 = CAN_BS2_2TQ;
  hcan1.Init.TimeTriggeredMode = DISABLE;
  hcan1.Init.AutoBusOff = DISABLE;
  hcan1.Init.AutoWakeUp = ENABLE;
  hcan1.Init.AutoRetransmission = ENABLE;
  hcan1.Init.ReceiveFifoLocked = DISABLE;
  hcan1.Init.TransmitFifoPriority = DISABLE;
  if (HAL_CAN_Init(&hcan1) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN CAN1_Init 2 */
	//Конфигурируем фильтр CAN
	sFilterConfig1Can1.FilterBank = 0;
	sFilterConfig1Can1.FilterMode = CAN_FILTERMODE_IDMASK;
	sFilterConfig1Can1.FilterScale = CAN_FILTERSCALE_32BIT;
//	sFilterConfig1Can1.FilterIdHigh = 0x2D8 << 5;
	sFilterConfig1Can1.FilterIdHigh = 0x0000;
	sFilterConfig1Can1.FilterIdLow = 0x0000;
//	sFilterConfig1Can1.FilterMaskIdHigh = 0x2D8 << 5;
	sFilterConfig1Can1.FilterMaskIdHigh = 0x0000;
	sFilterConfig1Can1.FilterMaskIdLow = 0x0000;
	sFilterConfig1Can1.FilterFIFOAssignment = CAN_RX_FIFO0;
	sFilterConfig1Can1.FilterActivation = ENABLE;
	sFilterConfig1Can1.SlaveStartFilterBank = 14;

	if (HAL_CAN_ConfigFilter(&hcan1, &sFilterConfig1Can1) != HAL_OK) {
		Error_Handler();
	}

	//включаем периферию
	if (HAL_CAN_Start(&hcan1) != HAL_OK) {
		Error_Handler();
	}

	//Активируем обработчики прерывания
	if (HAL_CAN_ActivateNotification(&hcan1, CAN_IT_RX_FIFO0_MSG_PENDING)
			!= HAL_OK) {
		Error_Handler();
	}

	if (HAL_CAN_ActivateNotification(&hcan1, CAN_IT_RX_FIFO1_MSG_PENDING)
			!= HAL_OK) {
		Error_Handler();
	}

	if (HAL_CAN_ActivateNotification(&hcan1, CAN_IT_ERROR) != HAL_OK) {
		Error_Handler();
	}
  /* USER CODE END CAN1_Init 2 */

}

/**
  * @brief CAN2 Initialization Function
  * @param None
  * @retval None
  */
static void MX_CAN2_Init(void)
{

  /* USER CODE BEGIN CAN2_Init 0 */

  /* USER CODE END CAN2_Init 0 */

  /* USER CODE BEGIN CAN2_Init 1 */

  /* USER CODE END CAN2_Init 1 */
  hcan2.Instance = CAN2;
  hcan2.Init.Prescaler = 21;
  hcan2.Init.Mode = CAN_MODE_NORMAL;
  hcan2.Init.SyncJumpWidth = CAN_SJW_1TQ;
  hcan2.Init.TimeSeg1 = CAN_BS1_13TQ;
  hcan2.Init.TimeSeg2 = CAN_BS2_2TQ;
  hcan2.Init.TimeTriggeredMode = DISABLE;
  hcan2.Init.AutoBusOff = DISABLE;
  hcan2.Init.AutoWakeUp = ENABLE;
  hcan2.Init.AutoRetransmission = ENABLE;
  hcan2.Init.ReceiveFifoLocked = DISABLE;
  hcan2.Init.TransmitFifoPriority = DISABLE;
  if (HAL_CAN_Init(&hcan2) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN CAN2_Init 2 */
	//Конфигурируем фильтр CAN
	sFilterConfig1Can2.FilterBank = 17;
	sFilterConfig1Can2.FilterMode = CAN_FILTERMODE_IDMASK;
	sFilterConfig1Can2.FilterScale = CAN_FILTERSCALE_32BIT;
	sFilterConfig1Can2.FilterIdHigh = 0x0000;
	sFilterConfig1Can2.FilterIdLow = 0x0000;
	sFilterConfig1Can2.FilterMaskIdHigh = 0x0000;
	sFilterConfig1Can2.FilterMaskIdLow = 0x0000;
	sFilterConfig1Can2.FilterFIFOAssignment = CAN_RX_FIFO0;
	sFilterConfig1Can2.FilterActivation = ENABLE;
	sFilterConfig1Can2.SlaveStartFilterBank = 15;

	if (HAL_CAN_ConfigFilter(&hcan2, &sFilterConfig1Can2) != HAL_OK) {
		Error_Handler();
		log1("Error apply CAN2 Filter");
	}

	//включаем периферию
	if (HAL_CAN_Start(&hcan2) != HAL_OK) {
		Error_Handler();
		log1("Error start CAN2");
	}

	//Активируем обработчики прерывания
	if (HAL_CAN_ActivateNotification(&hcan2, CAN_IT_RX_FIFO0_MSG_PENDING)
			!= HAL_OK) {
		Error_Handler();
		log1("Error Activate Notification CAN2 FIFO0");
	}

	if (HAL_CAN_ActivateNotification(&hcan2, CAN_IT_RX_FIFO1_MSG_PENDING)
			!= HAL_OK) {
		Error_Handler();
		log1("Error Activate Notification CAN2 FIFO1");
	}

	if (HAL_CAN_ActivateNotification(&hcan2, CAN_IT_ERROR) != HAL_OK) {
		Error_Handler();
		log1("Error Activate NotificationError CAN2");
	}
  /* USER CODE END CAN2_Init 2 */

}

/**
  * @brief SPI1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_SPI1_Init(void)
{

  /* USER CODE BEGIN SPI1_Init 0 */

  /* USER CODE END SPI1_Init 0 */

  /* USER CODE BEGIN SPI1_Init 1 */

  /* USER CODE END SPI1_Init 1 */
  /* SPI1 parameter configuration*/
  hspi1.Instance = SPI1;
  hspi1.Init.Mode = SPI_MODE_MASTER;
  hspi1.Init.Direction = SPI_DIRECTION_2LINES;
  hspi1.Init.DataSize = SPI_DATASIZE_8BIT;
  hspi1.Init.CLKPolarity = SPI_POLARITY_LOW;
  hspi1.Init.CLKPhase = SPI_PHASE_1EDGE;
  hspi1.Init.NSS = SPI_NSS_SOFT;
  hspi1.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_2;
  hspi1.Init.FirstBit = SPI_FIRSTBIT_MSB;
  hspi1.Init.TIMode = SPI_TIMODE_DISABLE;
  hspi1.Init.CRCCalculation = SPI_CRCCALCULATION_DISABLE;
  hspi1.Init.CRCPolynomial = 10;
  if (HAL_SPI_Init(&hspi1) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN SPI1_Init 2 */

  /* USER CODE END SPI1_Init 2 */

}

/**
  * @brief USART1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_USART1_UART_Init(void)
{

  /* USER CODE BEGIN USART1_Init 0 */

  /* USER CODE END USART1_Init 0 */

  /* USER CODE BEGIN USART1_Init 1 */

  /* USER CODE END USART1_Init 1 */
  huart1.Instance = USART1;
  huart1.Init.BaudRate = 115200;
  huart1.Init.WordLength = UART_WORDLENGTH_8B;
  huart1.Init.StopBits = UART_STOPBITS_1;
  huart1.Init.Parity = UART_PARITY_NONE;
  huart1.Init.Mode = UART_MODE_TX_RX;
  huart1.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart1.Init.OverSampling = UART_OVERSAMPLING_16;
  if (HAL_UART_Init(&huart1) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN USART1_Init 2 */
	HAL_NVIC_EnableIRQ(USART1_IRQn);
//	__HAL_UART_ENABLE_IT(&huart1, UART_IT_RXNE);
  /* USER CODE END USART1_Init 2 */

}

/**
  * @brief USART2 Initialization Function
  * @param None
  * @retval None
  */
static void MX_USART2_UART_Init(void)
{

  /* USER CODE BEGIN USART2_Init 0 */

  /* USER CODE END USART2_Init 0 */

  /* USER CODE BEGIN USART2_Init 1 */

  /* USER CODE END USART2_Init 1 */
  huart2.Instance = USART2;
  huart2.Init.BaudRate = 115200;
  huart2.Init.WordLength = UART_WORDLENGTH_8B;
  huart2.Init.StopBits = UART_STOPBITS_1;
  huart2.Init.Parity = UART_PARITY_NONE;
  huart2.Init.Mode = UART_MODE_TX_RX;
  huart2.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart2.Init.OverSampling = UART_OVERSAMPLING_16;
  if (HAL_UART_Init(&huart2) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN USART2_Init 2 */
//  HAL_NVIC_EnableIRQ(USART2_IRQn);
//	__HAL_UART_ENABLE_IT(&huart2, UART_IT_RXNE);
  /* USER CODE END USART2_Init 2 */

}

/**
  * @brief GPIO Initialization Function
  * @param None
  * @retval None
  */
static void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};

  /* GPIO Ports Clock Enable */
  __HAL_RCC_GPIOC_CLK_ENABLE();
  __HAL_RCC_GPIOH_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();
  __HAL_RCC_GPIOD_CLK_ENABLE();
  __HAL_RCC_GPIOE_CLK_ENABLE();

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOA, D2_Pin|D3_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(SPI1_CS_GPIO_Port, SPI1_CS_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(D4_GPIO_Port, D4_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pins : D2_Pin D3_Pin */
  GPIO_InitStruct.Pin = D2_Pin|D3_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

  /*Configure GPIO pin : SPI1_CS_Pin */
  GPIO_InitStruct.Pin = SPI1_CS_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(SPI1_CS_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pin : MCP2515_INT_Pin */
  GPIO_InitStruct.Pin = MCP2515_INT_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_IT_RISING;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(MCP2515_INT_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pin : D4_Pin */
  GPIO_InitStruct.Pin = D4_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(D4_GPIO_Port, &GPIO_InitStruct);

}

/* USER CODE BEGIN 4 */

int checkBufferEmpty(uint8_t *buffer, int size) {
	for (int i = 0; i < size; i++) {
		if (buffer[i] > 0) {
			return HAL_OK;
			break;
		}
	}

	return HAL_ERROR;
}

/**
 * Один байт команды от приложения - с Bluetooth адаптера (USART1) или по USB.
 * Байты собираются в строку, а конец строки (CR или LF) говорит основному циклу,
 * что команду можно разбирать - см. parseUsart1Message()
 */
void commandByteReceived(uint8_t byte) {
	if (rx_index_usart1 == 0) {
		for (int i = 0; i < USART_BUFF_SIZE; i++) {
			rx_temp_buffer_usart1[i] = 0;
			rx_real_data_buffer_usart1[i] = 0;
		}
	}

	if (byte != 13 && byte != 10) {
		if (rx_index_usart1 < USART_BUFF_SIZE) {
			rx_temp_buffer_usart1[rx_index_usart1] = (char) byte;
			rx_index_usart1++;
		}
	} else {
		rx_usart1_data_received = 1;
	}
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart) {
//	HAL_GPIO_TogglePin(D3_GPIO_Port, D3_Pin);
//	 HAL_UART_Transmit(&huart1, "FDDDD", sizeof("FDDDD"), 1000);

	if (huart->Instance == USART1) {
		commandByteReceived(rx_data_usart1);
		HAL_UART_Receive_IT(&huart1, &rx_data_usart1, 1);
	}

	//Обабатываем все, что получили от Arduino<->MCP2515 адаптера
	if (huart->Instance == USART2) {
		if (rx_index_usart2 == 0) {
			for (int i = 0; i < USART_BUFF_SIZE; i++) {
				rx_temp_buffer_usart2[i] = 0;
			}
		} else if (USART_BUFF_SIZE - rx_index_usart2 == 1) {
			rx_index_usart2 = 0;
			for (int i = 0; i < USART_BUFF_SIZE; i++) {
				rx_temp_buffer_usart2[i] = 0;
			}
		}

		if (rx_data_usart2 != 13) {
			rx_temp_buffer_usart2[rx_index_usart2] = (char) rx_data_usart2;
			rx_index_usart2++;
		} else {
			rx_usart2_data_received = 1;
		}

		HAL_UART_Receive_IT(&huart2, &rx_data_usart2, 1);
	}

}

void HAL_CAN_RxFifo0MsgPendingCallback(CAN_HandleTypeDef *hcan) {

	if (hcan == &hcan1) {
		uint8_t aData[8];
		if (HAL_CAN_GetRxMessage(hcan, CAN_RX_FIFO0, &can1RxHeader, aData)
				!= HAL_OK) {
			Error_Handler();
		} else {

			can1Id = can1RxHeader.StdId;
			can1Dlc = can1RxHeader.DLC;

			for (int i = 0; i < can1Dlc; i++) {
				can1Data[i] = aData[i];
			}

			//HAL_GPIO_TogglePin(D2_GPIO_Port, D2_Pin);

			/*			char charArray[5];  two bytes of hex = 4 characters, plus NULL terminator

			 if (can1RxHeader.StdId <= 0xFFFF) {
			 sprintf(&charArray[0], "%0x03X", (int) can1RxHeader.StdId);
			 }
			 HAL_UART_Transmit(&huart1, "CAN1 Message with ID: ",
			 sizeof("CAN1 Message with ID:"), 1000);
			 HAL_UART_Transmit(&huart1, charArray, 3, 1000);
			 HAL_UART_Transmit(&huart1, "\r\n", sizeof("\r\n"), 1000);*/
		}

	} else if (hcan == &hcan2) {
		uint8_t aData[8];
		if (HAL_CAN_GetRxMessage(hcan, CAN_RX_FIFO0, &can2RxHeader, aData)
				!= HAL_OK) {
			Error_Handler();
		} else {
			can2Id = can2RxHeader.StdId;
			can2Dlc = can2RxHeader.DLC;

			for (int i = 0; i < can2Dlc; i++) {
				can2Data[i] = aData[i];
			}

			//HAL_GPIO_TogglePin(D3_GPIO_Port, D3_Pin);

			/*			char charArray[5];  two bytes of hex = 4 characters, plus NULL terminator

			 if (can2RxHeader.StdId <= 0xFFFF) {
			 sprintf(&charArray[0], "%0x03X", (int) can2RxHeader.StdId);
			 }

			 //		HAL_GPIO_TogglePin(D3_GPIO_Port, D3_Pin);
			 HAL_UART_Transmit(&huart1, "CAN2 Message with ID: ",
			 sizeof("CAN1 Message with ID:"), 1000);
			 HAL_UART_Transmit(&huart1, charArray, 3, 1000);
			 HAL_UART_Transmit(&huart1, "\r\n", sizeof("\r\n"), 1000);*/
		}

	}

}

void HAL_ADCEx_InjectedConvCpltCallback(ADC_HandleTypeDef *hadc1) {
	long bat = HAL_ADCEx_InjectedGetValue(hadc1, ADC_INJECTED_RANK_1);
	long temp = HAL_ADCEx_InjectedGetValue(hadc1, ADC_INJECTED_RANK_2);
	long vref = HAL_ADCEx_InjectedGetValue(hadc1, ADC_INJECTED_RANK_3);

	VDD = 1.20 * 4096.0 / vref;
	VBat = 1.20 * 4096.0 / bat;

	float tt = temp;
	tt *= 3300;
	tt /= 0xfff; //Reading in mV
	tt /= (float) 1000.0; //Reading in Volts
	tt -= (float) 0.760; // Subtract the reference voltage at 25°C
	tt /= (float) .0025; // Divide by slope 2.5mV
	tt += (float) 25.0; // Add the 25°C
	cpuTemp = tt;

}

void log1(char *message) {
	HAL_UART_Transmit(&huart2, message, sizeof(message), 1000);
}

/**
 * Шина CAN1 идет в MM шину автомобиля
 */
void sendToCan1(uint32_t packetId, uint8_t dlc, uint8_t aData[]) {
	CAN_TxHeaderTypeDef canTxHeader;
	canTxHeader.DLC = dlc;
	canTxHeader.ExtId = 0;
	canTxHeader.StdId = packetId;
	canTxHeader.RTR = CAN_RTR_DATA;
	canTxHeader.IDE = CAN_ID_STD;
	canTxHeader.TransmitGlobalTime = DISABLE;

	HAL_CAN_AddTxMessage(&hcan1, &canTxHeader, aData, &txMailBox);

	if (DEBUG_ENABLED) {

		uint8_t msg[128] = { 0, };

		if (dlc == 1) {
			sprintf(msg, "CAN1TX ID: 0x%03X, Data: 0x%02X\r\n", (int) packetId,
					aData[0]);
		} else if (dlc == 2) {
			sprintf(msg, "CAN1TX ID: 0x%03X, Data: 0x%02X 0x%02X\r\n",
					(int) packetId, aData[0], aData[1]);
		} else if (dlc == 3) {
			sprintf(msg, "CAN1TX ID: 0x%03X, Data: 0x%02X 0x%02X 0x%02X\r\n",
					(int) packetId, aData[0], aData[1], aData[2]);
		} else if (dlc == 4) {
			sprintf(msg,
					"CAN1TX ID: 0x%03X, Data: 0x%02X 0x%02X 0x%02X 0x%02X\r\n",
					(int) packetId, aData[0], aData[1], aData[2], aData[3]);
		} else if (dlc == 5) {
			sprintf(msg,
					"CAN1TX ID: 0x%03X, Data: 0x%02X 0x%02X 0x%02X 0x%02X 0x%02X\r\n",
					(int) packetId, aData[0], aData[1], aData[2], aData[3],
					aData[4]);
		} else if (dlc == 6) {
			sprintf(msg,
					"CAN1TX ID: 0x%03X, Data: 0x%02X 0x%02X 0x%02X 0x%02X 0x%02X 0x%02X\r\n",
					(int) packetId, aData[0], aData[1], aData[2], aData[3],
					aData[4], aData[5]);
		} else if (dlc == 7) {
			sprintf(msg,
					"CAN1TX ID: 0x%03X, Data: 0x%02X 0x%02X 0x%02X 0x%02X 0x%02X 0x%02X 0x%02X\r\n",
					(int) packetId, aData[0], aData[1], aData[2], aData[3],
					aData[4], aData[5], aData[6]);
		} else if (dlc == 8) {
			sprintf(msg,
					"CAN1TX ID: 0x%03X, Data: 0x%02X 0x%02X 0x%02X 0x%02X 0x%02X 0x%02X 0x%02X 0x%02X\r\n",
					(int) packetId, aData[0], aData[1], aData[2], aData[3],
					aData[4], aData[5], aData[6], aData[7]);
		}

		uint8_t k = 0;
		for (int i = 0; i < 128; i++) {
			k = i;
			if (msg[i] == 0) {
				break;
			}
		}
		if (k > 0 == 1) {
//		CDC_Transmit_FS(msg, k);
//			sendToUart2(msg, k);
			HAL_Delay(1);
		}
	}
}

/**
 * Шина CAN2 идет в MM шину магнитолы
 */
void sendToCan2(uint32_t packetId, uint8_t dlc, uint8_t aData[]) {
	CAN_TxHeaderTypeDef canTxHeader;
	canTxHeader.DLC = dlc;
	canTxHeader.ExtId = 0;
	canTxHeader.StdId = packetId;
	canTxHeader.RTR = CAN_RTR_DATA;
	canTxHeader.IDE = CAN_ID_STD;
	canTxHeader.TransmitGlobalTime = DISABLE;

	HAL_CAN_AddTxMessage(&hcan2, &canTxHeader, aData, &txMailBox);

	uint8_t msg[128] = { 0, };

	if (dlc == 1) {
		sprintf(&msg, "CAN2TX ID: 0x%03X, Data: 0x%02X\r\n", (int) packetId,
				aData[0]);
	} else if (dlc == 2) {
		sprintf(&msg, "CAN2TX ID: 0x%03X, Data: 0x%02X 0x%02X\r\n",
				(int) packetId, aData[0], aData[1]);
	} else if (dlc == 3) {
		sprintf(&msg, "CAN2TX ID: 0x%03X, Data: 0x%02X 0x%02X 0x%02X\r\n",
				(int) packetId, aData[0], aData[1], aData[2]);
	} else if (dlc == 4) {
		sprintf(&msg,
				"CAN2TX ID: 0x%03X, Data: 0x%02X 0x%02X 0x%02X 0x%02X\r\n",
				(int) packetId, aData[0], aData[1], aData[2], aData[3]);
	} else if (dlc == 5) {
		sprintf(&msg,
				"CAN2TX ID: 0x%03X, Data: 0x%02X 0x%02X 0x%02X 0x%02X 0x%02X\r\n",
				(int) packetId, aData[0], aData[1], aData[2], aData[3],
				aData[4]);
	} else if (dlc == 6) {
		sprintf(&msg,
				"CAN2TX ID: 0x%03X, Data: 0x%02X 0x%02X 0x%02X 0x%02X 0x%02X 0x%02X\r\n",
				(int) packetId, aData[0], aData[1], aData[2], aData[3],
				aData[4], aData[5]);
	} else if (dlc == 7) {
		sprintf(&msg,
				"CAN2TX ID: 0x%03X, Data: 0x%02X 0x%02X 0x%02X 0x%02X 0x%02X 0x%02X 0x%02X\r\n",
				(int) packetId, aData[0], aData[1], aData[2], aData[3],
				aData[4], aData[5], aData[6]);
	} else if (dlc == 8) {
		sprintf(&msg,
				"CAN2TX ID: 0x%03X, Data: 0x%02X 0x%02X 0x%02X 0x%02X 0x%02X 0x%02X 0x%02X 0x%02X\r\n",
				(int) packetId, aData[0], aData[1], aData[2], aData[3],
				aData[4], aData[5], aData[6], aData[7]);
	}

	uint8_t k = 0;
	for (int i = 0; i < 128; i++) {
		k = i;
		if (msg[i] == 0) {
			break;
		}
	}
	if (k > 0) {
		//		CDC_Transmit_FS(msg, k);
//		sendToUart2(msg, k);
		HAL_Delay(10);
	}
}

void sendToUart1(char *message, int length) {
	HAL_UART_Transmit(&huart1, message, length, 1000);
	CDC_Transmit_FS(message, length);
}

void sendToUart2(char *message, int length) {
	HAL_UART_Transmit(&huart2, message, length, 1000);
//	USBH_CDC_Transmit(&hUsbDeviceFS, message, length);
	CDC_Transmit_FS(message, length);
}

void mainDoWork(int off) {

	static uint32_t lastSendArr3 = 0;
	static uint32_t lastSendArr12 = 0;

	uint8_t arr1[1] = { 0x12 };
	uint8_t arr2[3] = { 0x80, 0x22, 0xA5 };
	uint8_t arr3[4] = { 0x52, 0x94, 0x4A, 0x20 };

	if (off == 1) {
		arr1[0] = 0x11;
	}

	if (absolute(HAL_GetTick() - lastSendArr3) >= 3000) {
		sendToCan1(0x4D0, 4, arr3);
		lastSendArr3 = HAL_GetTick();
	}

	if (absolute(HAL_GetTick() - lastSendArr12) >= 1000) {
		sendToCan1(0x2E3, 1, arr1);
		sendToCan1(0x2E4, 3, arr2);
		lastSendArr12 = HAL_GetTick();
	}
}

/**
 * Данные, принятые по USB Virtual ComPort - те же команды приложения, что приходят по USART1.
 * Вызывается из прерывания USB, поэтому байты здесь только складываются в строку,
 * а разбирает ее основной цикл - parseUsart1Message()
 */
void cdc_received_data(uint8_t *buff, uint16_t length) {
	for (uint16_t i = 0; i < length; i++) {
		commandByteReceived(buff[i]);
	}
}
/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
	/* User can add his own implementation to report the HAL error return state */

  /* USER CODE END Error_Handler_Debug */
}

#ifdef  USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     tex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */

