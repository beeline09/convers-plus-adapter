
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

	