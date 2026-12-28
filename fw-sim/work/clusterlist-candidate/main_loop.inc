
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
	