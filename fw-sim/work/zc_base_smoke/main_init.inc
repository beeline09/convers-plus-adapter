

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

  