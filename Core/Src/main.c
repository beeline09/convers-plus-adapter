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
#include <inttypes.h>
#include "defs.h"
#include "reverse_channel.h"
#include "link_v2.h"
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */
//Размеры очередей - степени двойки: индекс в них получается маской
//Байты на приём: кадр протокола v2 доходит до 520 байтов и по USB приходит пакетами по 64 за доли миллисекунды -
//кольцо должно вместить несколько пакетов, пока основной цикл до них не доберётся (128 хватало текстовым строкам)
#define RX_RING_SIZE 512
//Очередь на отправку вмещает всё, что может накопиться, пока шина не спешит: старт MP3, следом радио
//и все периодические задания разом дают тридцать три кадра (сценарий modeswitch в симуляторе), больше
//не находилось. Тридцати двух не хватило: один кадр терялся
#define CAN_TX_QUEUE_SIZE 64
#define CAN_RX_QUEUE_SIZE 16          // принятые кадры, ждущие пересылки на другую шину

//Кадры уходят из очереди в почтовые ящики не чаще одного в миллисекунду: как раньше, но без ожидания
#define CAN_SEND_INTERVAL_MS 1
//Один пакет USB: столько контроллер кладёт в буфер конечной точки за одну передачу
#define USB_PACKET_SIZE 64
//Все три ящика заняты дольше этого - на шине никого нет, и накопившиеся кадры устарели
#define CAN_STALL_MS 250
//Кольцо на одного писателя и одного читателя: счётчики растут свободно и сворачиваются, а индекс - их младшие биты
typedef struct {
	uint8_t data[RX_RING_SIZE];
	volatile uint16_t written;
	volatile uint16_t read;
} ByteRing;

//Источник команд приложения: прерывание бросает байты в кольцо, основной цикл собирает из них кадры v2 (link_v2.c)
typedef struct {
	ByteRing ring;
	uint32_t dropped;
	LinkRx link;
} LineSource;

typedef struct {
	uint32_t id;
	uint8_t dlc;
	uint8_t data[8];
} CanFrame;

//На отправку: и кладёт, и забирает основной цикл
typedef struct {
	CanFrame frames[CAN_TX_QUEUE_SIZE];
	uint16_t count;
	uint16_t first;
	uint32_t lastSend;
	uint32_t stalledSince;
	uint32_t dropped;
} CanTxQueue;

//Принятые кадры: кладёт прерывание, забирает основной цикл
typedef struct {
	CanFrame frames[CAN_RX_QUEUE_SIZE];
	volatile uint16_t written;
	volatile uint16_t read;
	volatile uint32_t dropped;
} CanRxQueue;

//Состояние выхода приложения: текстовых сообщений больше нет (протокол v2 - link_v2.c), осталось состояние передатчика
typedef struct {
	uint16_t length;              //всегда 0: оставлено, чтобы снимки состояния прошивки (fw-sim) читались как раньше
	volatile uint16_t sending;    //сколько байтов передатчик читает прямо сейчас: до конца отправки их трогать нельзя
	uint8_t ready;                //USB: хост настроил устройство и принимает передачи
	uint32_t dropped;             //сообщения, от которых отказались, - в текстовом протоколе; теперь всегда 0
} DebugTx;
/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
CAN_HandleTypeDef hcan1;
CAN_HandleTypeDef hcan2;

SPI_HandleTypeDef hspi1;

UART_HandleTypeDef huart1;
UART_HandleTypeDef huart2;

/* USER CODE BEGIN PV */
CAN_FilterTypeDef sFilterConfig1Can1;
CAN_FilterTypeDef sFilterConfig1Can2;

//Последний байт каждого UART: его ждёт HAL_UART_Receive_IT
uint8_t rx_data_usart1;
uint8_t rx_data_usart2;

//Команды приложения: с Bluetooth адаптера (USART1) и по USB. На USART2 когда-то был адаптер Arduino<->MCP2515
LineSource linesUsart1;
LineSource linesUsart2;
LineSource linesUsb;

CanTxQueue can1Tx;
CanTxQueue can2Tx;
CanRxQueue can1Rx;
CanRxQueue can2Rx;
uint32_t txMailBox = CAN_TX_MAILBOX0;

//Состояние выходов приложения: Arduino на USART2, Bluetooth на USART1, USB
DebugTx uart2Tx;
DebugTx uart1Tx;
DebugTx usbTx;

//Момент, когда приложение последний раз прислало кадр
uint32_t lastPing = 0;

uint32_t canErrorCount = 0;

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
/* USER CODE BEGIN PFP */
static void uartLinkSendNext(UART_HandleTypeDef *huart);
static void usbLinkSendNext(void);
static void usbHostGone(void);
static void watchdogStart(void);
//Строка экрана AUX и Bluetooth - кадр RDS, его шлёт та же работа, что и на радио (radio_worker.c)
void jobRDS(void);

/**
 * Проверяем, есть ли сообщения в CAN1
 * Если есть, то передаём их в магнитолу
 * Вообще, все, что приходит из CAN1 передается сразу в CAN2 - в ГУ.
 */
void checkCan1Message(void);

/**
 * Проверяем, есть ли сообщение к CAN2 (ГУ)
 * ловим айди 2E3 и смотрим выключена магнитола или нет
 * Все остальное должно управляться логикой
 * Если нет пинга от приложения в ГУ, то надо пробрасывать все
 * иначе, обрабатываем пакет - определяем включена магнитола или нет.
 */
void checkCan2Message(void);

/**
 * Данные, которые раньше приходили от Arduino<->MCP2515 адаптера
 */
void parseUsart2Message(void);

/**
 * Команды приложения - с Bluetooth адаптера (USART1) и по USB
 */
void parseAppCommands(void);

//Всё, что накопилось в очередях, уходит без ожидания
void canTransmit(void);
void uartTransmit(void);
void usbTransmit(void);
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

  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */
	//Сторожевой таймер настраивается первым делом: после сброса он может уже считать - тогда у программы
	//есть доли секунды, а не четыре секунды, чтобы до сюда добраться
	__HAL_DBGMCU_FREEZE_IWDG();
	watchdogStart();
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
/* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */

	//HAL_UART_Transmit(&huart1, "Hello!\r\n", sizeof("Hello!\r\n"), 1000);
	while (1) {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */

		checkCan1Message();
		checkCan2Message();

		parseUsart2Message();
		parseAppCommands();

		//Циклические кадры приложения уходят в любом режиме: где задан такой кадр, собственного кадра адаптера там нет
		cyclicDoWork();

		//Сообщение приложения приборке по частям и приём её сообщений (протокол v2)
		linkV2DoWork();

		if (mode == MODE_RAW) {
			//«Сырая магнитола»: на шину автомобиля уходят только кадры приложения - циклические (SET_FRAME)
			//и разовые (SEND_FRAME); собственные работы адаптера молчат
		} else {
			volumesDoWork();
			int isOff = 0;
			if (mode == MODE_MP3) {
				mp3DoWork();
			} else if (mode == MODE_AUX) {
				auxDoWork();
				//Строка экрана AUX - это кадр RDS (1E9): на нём название трека, как на радио
				jobRDS();
			} else if (mode == MODE_BLUETOOTH) {
				//Пока замещаем аухом, потом сделаю либо режим блютуз, либо ipod
				auxDoWork();
				jobRDS();
			} else if (mode == MODE_OFF) {
				isOff = 1;
			} else if (mode == MODE_RADIO) {
				radioDoWork();
			}

			mainDoWork(isOff);

			naviDoWork();
		}

		//Всё, что накопили задания и шлюзы, уходит дальше без ожидания
		canTransmit();
		uartTransmit();
		usbTransmit();

		//Сторожевой таймер видит, что цикл жив
		IWDG->KR = 0xAAAA;

		//До следующего прерывания - байта с UART или USB, кадра CAN, конца отправки или тика - делать нечего,
		//и процессор спит, а не крутится вхолостую
		__WFI();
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
  hcan1.Init.AutoBusOff = ENABLE;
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
  hcan2.Init.AutoBusOff = ENABLE;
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
	}

	//включаем периферию
	if (HAL_CAN_Start(&hcan2) != HAL_OK) {
		Error_Handler();
	}

	//Активируем обработчики прерывания
	if (HAL_CAN_ActivateNotification(&hcan2, CAN_IT_RX_FIFO0_MSG_PENDING)
			!= HAL_OK) {
		Error_Handler();
	}

	if (HAL_CAN_ActivateNotification(&hcan2, CAN_IT_RX_FIFO1_MSG_PENDING)
			!= HAL_OK) {
		Error_Handler();
	}

	if (HAL_CAN_ActivateNotification(&hcan2, CAN_IT_ERROR) != HAL_OK) {
		Error_Handler();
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
/* ==================== Приём команд ==================== */

//Вызывается из прерывания: байт падает в кольцо, остальное сделает основной цикл
void lineByte(LineSource *source, uint8_t byte) {
	ByteRing *ring = &source->ring;
	if ((uint16_t) (ring->written - ring->read) >= RX_RING_SIZE) {
		//Кольцо полно: основной цикл не успевает, байт теряется
		source->dropped++;
		return;
	}
	ring->data[ring->written & (RX_RING_SIZE - 1)] = byte;
	ring->written++;
}

/**
 * Достаёт из кольца всё, что пришло с прошлого прохода цикла, и разбирает собранные кадры v2.
 *
 * Кадр - от разделителя до разделителя (нулевой байт); байты между ними идут в декодер COBS (link_v2.c).
 * Текстового протокола в прошивке нет: строка старого приложения, как и любой мусор, кадром не собирается
 * и молча выбрасывается
 */
static void applyFrames(LineSource *source, uint8_t port) {
	ByteRing *ring = &source->ring;
	while (ring->read != ring->written) {
		uint8_t byte = ring->data[ring->read & (RX_RING_SIZE - 1)];
		ring->read++;
		if (byte == 0) {
			if (linkRxEnd(&source->link)) {
				linkV2Handle(port, source->link.frame, source->link.length);
				lastPing = HAL_GetTick();
			}
			linkRxReset(&source->link);
			continue;
		}
		linkRxByte(&source->link, byte);
	}
}

//Разбирает всё, что накопилось в источнике с прошлого прохода цикла: port - выход (DEBUG_*), которым приложению отвечают
static void applyLines(LineSource *source, uint8_t port) {
	applyFrames(source, port);
}

void parseAppCommands(void) {
	applyLines(&linesUsart1, DEBUG_USART1);
	applyLines(&linesUsb, DEBUG_USB);
}

void parseUsart2Message(void) {
	applyLines(&linesUsart2, DEBUG_UART2);
}

/**
 * Данные, принятые по USB Virtual ComPort - те же команды приложения, что приходят по USART1.
 * Вызывается из прерывания USB, поэтому байты здесь только попадают в кольцо,
 * а разбирает их основной цикл - parseAppCommands()
 */
void cdc_received_data(uint8_t *buff, uint16_t length) {
	for (uint16_t i = 0; i < length; i++) {
		lineByte(&linesUsb, buff[i]);
	}
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart) {
	if (huart->Instance == USART1) {
		lineByte(&linesUsart1, rx_data_usart1);
		HAL_UART_Receive_IT(huart, &rx_data_usart1, 1);
	}
	//Обрабатываем всё, что получили от Arduino<->MCP2515 адаптера
	if (huart->Instance == USART2) {
		lineByte(&linesUsart2, rx_data_usart2);
		HAL_UART_Receive_IT(huart, &rx_data_usart2, 1);
	}
}

/**
 * Помехи на линии или пропущенный байт останавливают приём внутри HAL - сам он больше не запустится,
 * и команды перестанут приниматься до перезагрузки. Здесь приём запускается заново
 */
void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart) {
	//Флаги ошибок сбрасываются чтением регистра состояния, а затем регистра данных
	__HAL_UART_CLEAR_OREFLAG(huart);
	__HAL_UART_CLEAR_NEFLAG(huart);
	__HAL_UART_CLEAR_FEFLAG(huart);
	__HAL_UART_CLEAR_PEFLAG(huart);
	huart->ErrorCode = HAL_UART_ERROR_NONE;
	//Кроме переполнения HAL приём не прерывает - там он продолжится сам
	if (huart->RxState != HAL_UART_STATE_READY) {
		return;
	}
	if (huart->Instance == USART1) {
		HAL_UART_Receive_IT(huart, &rx_data_usart1, 1);
	}
	if (huart->Instance == USART2) {
		HAL_UART_Receive_IT(huart, &rx_data_usart2, 1);
	}
}

/* ==================== CAN ==================== */

//Вызывается из прерывания: выгребает из FIFO контроллера всё, что накопилось
static void canFramesReceived(CanRxQueue *queue, CAN_HandleTypeDef *hcan, uint32_t fifo) {
	CAN_RxHeaderTypeDef header;
	uint8_t data[8];
	while (HAL_CAN_GetRxMessage(hcan, fifo, &header, data) == HAL_OK) {
		if ((uint16_t) (queue->written - queue->read) >= CAN_RX_QUEUE_SIZE) {
			//Основной цикл не успевает пересылать: кадр теряется
			queue->dropped++;
			continue;
		}
		CanFrame *frame = &queue->frames[queue->written & (CAN_RX_QUEUE_SIZE - 1)];
		frame->id = header.StdId;
		frame->dlc = header.DLC < 8 ? header.DLC : 8;
		for (int i = 0; i < 8; i++) {
			frame->data[i] = data[i];
		}
		queue->written++;
	}
}

void HAL_CAN_RxFifo0MsgPendingCallback(CAN_HandleTypeDef *hcan) {
	canFramesReceived(hcan == &hcan1 ? &can1Rx : &can2Rx, hcan, CAN_RX_FIFO0);
}

void HAL_CAN_RxFifo1MsgPendingCallback(CAN_HandleTypeDef *hcan) {
	canFramesReceived(hcan == &hcan1 ? &can1Rx : &can2Rx, hcan, CAN_RX_FIFO1);
}

//С включённым автоматическим выходом из bus-off контроллер возвращается на шину сам
void HAL_CAN_ErrorCallback(CAN_HandleTypeDef *hcan) {
	(void) hcan;
	canErrorCount++;
}

static int canRxPop(CanRxQueue *queue, CanFrame *frame) {
	if (queue->read == queue->written) {
		return 0;
	}
	*frame = queue->frames[queue->read & (CAN_RX_QUEUE_SIZE - 1)];
	queue->read++;
	return 1;
}

void checkCan1Message(void) {
	CanFrame frame;
	while (canRxPop(&can1Rx, &frame)) {
		HAL_GPIO_TogglePin(D2_GPIO_Port, D2_Pin);
		//Запрос приборки к головному устройству: о нём узнаёт приложение, оно же и отвечает
		clusterFrameReceived(frame.id, frame.data, frame.dlc);
		sendToCan2(frame.id, frame.dlc, frame.data);
	}
}

void checkCan2Message(void) {
	CanFrame frame;
	while (canRxPop(&can2Rx, &frame)) {
		HAL_GPIO_TogglePin(D3_GPIO_Port, D3_Pin);
		//Кадры с шины магнитолы дальше пока не идут
	}
}

//Кладёт кадр в очередь - в почтовый ящик он уйдёт в конце прохода цикла
static void canSend(CanTxQueue *queue, uint32_t packetId, uint8_t dlc, const uint8_t aData[]) {
	if (queue->count == CAN_TX_QUEUE_SIZE) {
		queue->dropped++;
		return;
	}
	CanFrame *frame = &queue->frames[(queue->first + queue->count) & (CAN_TX_QUEUE_SIZE - 1)];
	frame->id = packetId;
	frame->dlc = dlc < 8 ? dlc : 8;
	//Массив вызывающего может быть короче восьми байт: дополнительные байты кадра в него не заходят
	for (int i = 0; i < 8; i++) {
		frame->data[i] = i < frame->dlc ? aData[i] : 0;
	}
	queue->count++;
}

/**
 * Шина CAN1 идет в MM шину автомобиля
 */
void sendToCan1(uint32_t packetId, uint8_t dlc, const uint8_t aData[]) {
	//Пока приложение передаёт на этом id своё сообщение, кадры заданий адаптера оборвали бы его приём
	if (appBusyOn(packetId)) {
		return;
	}
	//Циклический кадр приложения на этом id заменяет собственный кадр адаптера - в любом режиме: так выключатели
	//устройств приложения (телефонный модуль, чейнджер, USB) действуют и в режимах M1...M4
	if (cyclicActive(packetId)) {
		return;
	}
	//А когда приложение изобразило магнитолу без этого устройства, его кадр и вовсе не должен уходить
	if (ownFrameMuted(packetId)) {
		return;
	}
	canSend(&can1Tx, packetId, dlc, aData);
}

//Тот же путь без условий: для приложения, оно само решает, что и когда посылать
void sendToCan1Direct(uint32_t packetId, uint8_t dlc, const uint8_t aData[]) {
	canSend(&can1Tx, packetId, dlc, aData);
}

/**
 * Шина CAN2 идет в MM шину магнитолы
 */
void sendToCan2(uint32_t packetId, uint8_t dlc, const uint8_t aData[]) {
	canSend(&can2Tx, packetId, dlc, aData);
}

//Переносит из очереди в почтовый ящик один кадр, если пришло его время
static void canTransmitQueue(CAN_HandleTypeDef *handle, CanTxQueue *queue) {
	if (queue->count == 0) {
		return;
	}
	uint32_t now = HAL_GetTick();
	if (HAL_CAN_GetTxMailboxesFreeLevel(handle) == 0) {
		//Все три ящика заняты: на шине никого нет, или она неисправна
		if (queue->stalledSince == 0) {
			queue->stalledSince = now;
		} else if (now - queue->stalledSince >= CAN_STALL_MS) {
			//Накопившиеся кадры устарели: когда шина оживёт, первыми пойдут актуальные
			queue->dropped += queue->count;
			queue->count = 0;
		}
		return;
	}
	queue->stalledSince = 0;
	if (queue->lastSend != 0 && now - queue->lastSend < CAN_SEND_INTERVAL_MS) {
		return;
	}
	CanFrame *frame = &queue->frames[queue->first];
	CAN_TxHeaderTypeDef header;
	header.DLC = frame->dlc;
	header.ExtId = 0;
	header.StdId = frame->id;
	header.RTR = CAN_RTR_DATA;
	header.IDE = CAN_ID_STD;
	header.TransmitGlobalTime = DISABLE;
	if (HAL_CAN_AddTxMessage(handle, &header, frame->data, &txMailBox) == HAL_OK) {
		if (handle == &hcan1) {
			//Шина автомобиля слышит этот кадр обратно: обратный канал не пересылает его приложению
			ownFrameSent(frame->id, frame->data, frame->dlc);
		}
		queue->first = (queue->first + 1) & (CAN_TX_QUEUE_SIZE - 1);
		queue->count--;
		queue->lastSend = now;
	}
}

void canTransmit(void) {
	canTransmitQueue(&hcan1, &can1Tx);
	canTransmitQueue(&hcan2, &can2Tx);
}

/* ==================== Отладочный вывод ==================== */

//Максимальный кусок, который передатчик читает из кольца v2 за один раз: и UART, и USB хватает
#define LINK_TX_CHUNK 64

//Кадры ждут в очереди выхода (link_v2.c)
static LinkTx *uartLinkQueue(UART_HandleTypeDef *huart) {
	return linkV2Output(huart->Instance == USART1 ? DEBUG_USART1 : DEBUG_UART2);
}

//Отдаёт UART следующий кусок очереди кадров v2, когда передатчик свободен
static void uartLinkSendNext(UART_HandleTypeDef *huart) {
	LinkTx *link = uartLinkQueue(huart);
	if (link == 0 || link->sending != 0 || huart->gState != HAL_UART_STATE_READY) {
		return;
	}
	uint16_t count = 0;
	uint8_t *data = linkTxNext(link, &count);
	if (count == 0) {
		return;
	}
	if (count > LINK_TX_CHUNK) {
		count = LINK_TX_CHUNK;
	}
	//Передатчик читает эти байты до конца отправки: очередь подвинется только в HAL_UART_TxCpltCallback
	link->sending = count;
	if (HAL_UART_Transmit_IT(huart, data, count) != HAL_OK) {
		link->sending = 0;
	}
}

//Передатчик UART закончил кусок из очереди кадров: эти байты из очереди уходят
void HAL_UART_TxCpltCallback(UART_HandleTypeDef *huart) {
	if (huart->Instance != USART1 && huart->Instance != USART2) {
		return;
	}
	LinkTx *link = uartLinkQueue(huart);
	if (link != 0 && link->sending != 0) {
		linkTxConsumed(link, link->sending);
		link->sending = 0;
	}
}

void uartTransmit(void) {
	uartLinkSendNext(&huart1);
	uartLinkSendNext(&huart2);
}

/**
 * Передача закончилась - или хост настроил устройство заново, и тогда прежних передач больше нет:
 * ушедший кусок больше никто не читает, и можно отправлять следующее. Вызывается из прерывания USB
 */
void cdc_transmit_complete(void) {
	//Закончилась передача: текстового сообщения из места или куска из очереди кадров v2 (link_v2.c)
	LinkTx *link = linkV2Output(DEBUG_USB);
	if (link->sending != 0) {
		linkTxConsumed(link, link->sending);
		link->sending = 0;
	}
	usbTx.sending = 0;
	usbTx.ready = 1;
}

//Отдаёт USB следующий пакет очереди кадров v2, когда ни одна передача не идёт
static void usbLinkSendNext(void) {
	LinkTx *link = linkV2Output(DEBUG_USB);
	if (!usbTx.ready || link->sending != 0) {
		return;
	}
	uint16_t count = 0;
	uint8_t *data = linkTxNext(link, &count);
	if (count == 0) {
		return;
	}
	if (count > USB_PACKET_SIZE) {
		count = USB_PACKET_SIZE;
	}
	//Отмечаем кусок как уходящий до вызова: передача может закончиться и внутри него
	link->sending = count;
	uint8_t result = CDC_Transmit_FS(data, count);
	if (result == USBD_BUSY) {
		link->sending = 0;
	} else if (result != USBD_OK) {
		usbHostGone();
	}
}

//Хост отключился, не дочитав: этот вывод больше не принимает, копить для него нечего; новое приложение
//начнёт с HELLO
static void usbHostGone(void) {
	LinkTx *link = linkV2Output(DEBUG_USB);
	link->sending = 0;
	linkTxReset(link);
	usbTx.sending = 0;
	usbTx.ready = 0;
	linkRxReset(&linesUsb.link);
}

//Отправляет следующий пакет - один, потому что столько вмещает одна передача
void usbTransmit(void) {
	usbLinkSendNext();
}

/* ==================== Самоконтроль ==================== */

/**
 * Сторожевой таймер: LSI 32 кГц с делителем 32 даёт 1 кГц, счёт до 4096 - около четырёх секунд
 * (генератор неточный, выходит от трёх до восьми).
 * Если основной цикл остановится, устройство перезапустится, а не замолчит.
 * Под отладчиком таймер останавливается вместе с процессором (__HAL_DBGMCU_FREEZE_IWDG):
 * иначе остановка в точке останова перезапускала бы плату
 */
static void watchdogStart(void) {
	IWDG->KR = 0xCCCC;        //пуск
	IWDG->KR = 0x5555;        //разрешение менять делитель и перезагрузку
	IWDG->PR = IWDG_PR_PR_2;  //делитель 32
	IWDG->RLR = 4095;
	//Новые значения входят в силу через несколько тактов LSI
	for (int guard = 0; guard < 10000 && IWDG->SR != 0; guard++) {
	}
	IWDG->KR = 0xAAAA;        //перезагрузка счётчика
}

void mainDoWork(int off) {

	static uint32_t lastSendArr3 = 0;
	static uint32_t lastSendArr12 = 0;

	uint8_t arr1[1] = { 0x12 };
	//Байт 0 кадра 2E4 — от состояния навигации, одинаковый с тем, что шлёт режим (mp3_worker.c, aux_worker.c)
	uint8_t arr2[3] = { 0x80, 0x22, 0xA5 };
	uint8_t arr3[4] = { 0x52, 0x94, 0x4A, 0x20 };

	if (off == 1) {
		arr1[0] = 0x11;
	}
	arr2[0] = naviSourceState();

	if (absolute(HAL_GetTick() - lastSendArr3) >= 3000) {
		sendToCan1(0x4D0, 4, arr3);
		lastSendArr3 = HAL_GetTick();
	}

	if (absolute(HAL_GetTick() - lastSendArr12) >= 1000) {
		sendToCan1(0x2E3, 1, arr1);
		sendToCan1(0x2E4, 3, arr2);
		lastSendArr12 = HAL_GetTick();
	}

	//Возможности магнитолы, раз в секунду. Без них приборка не знает ни о телефоне, ни об устройствах доп. входа:
	//4D4 — биты 0…3 байта 0: 1…3 — телефонный модуль есть (пункт «Телефон»), любое действительное значение — есть AUX1
	//4DC — бит 0 с битом 2 байта 0 (биты 3 и 5) — iPod, с битом 4 (биты 3 и 7) — USB: список устройств доп. входа
	//4D5 — биты 4…7 байта 0: 1 — текст CD доступен
	static uint32_t lastSendCaps = 0;
	uint8_t caps4[8] = { 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };
	uint8_t capsC[8] = { 0xA8, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };
	uint8_t caps5[8] = { 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };
	if (absolute(HAL_GetTick() - lastSendCaps) >= 1000) {
		sendToCan1(0x4D4, 8, caps4);
		sendToCan1(0x4DC, 8, capsC);
		sendToCan1(0x4D5, 8, caps5);
		lastSendCaps = HAL_GetTick();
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

