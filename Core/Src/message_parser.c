/*
 * message_parser.c
 *
 *  Created on: 20 июн. 2020 г.
 *      Author: adiga
 */

#include "message_parser.h"

void answerError(uint8_t message[]) {
	sprintf(errorMessage, "%s", message);
	errorExist = 1;
}

/**
 * @param dataType == 0 - RDS
 * @param dataType == 1 - MP3_FOLDER
 * @param dataType == 2 - MP3_FILE
 * @param dataType == 3 - MP3_ARTIST
 * @param dataType == 4 - MP3_ALBUM
 * @param dataType == 5 - MP3_TRACK
 * @param dataType == 6 - NAVI_TEXT
 */

void convertFromUtf8(uint8_t data[], uint8_t length, int dataType) {
	uint32_t tmp[length];
	uint8_t result[length];

	for (int i = 0; i < length; i++) {
		tmp[i] = 0;
		result[i] = 0;
	}
	int counter = length;
	int temp_rds_counter = 0;
	while (counter != 0 && temp_rds_counter < length) {
		int pos = length - counter;
		if (data[pos] <= 127) {
			tmp[temp_rds_counter] = data[pos];
		} else if (pos + 1 < length) {
			uint8_t byte1 = data[pos];
			uint8_t byte2 = data[pos + 1];

			uint16_t bt = (byte2 | (uint16_t) (byte1) << 8);

			tmp[temp_rds_counter] = bt;
			counter--;
		} else {
			tmp[temp_rds_counter] = data[pos];
		}

		temp_rds_counter++;
		counter--;
	}

//	if (tmp[0] == 84 && tmp[1]==75) {
//		sendToUart1("s", 1);
//	}

	for (int i = 0; i < length; i++) {
		if (tmp[i] <= 127) {
			result[i] = tmp[i];
		} else {
			result[i] = 0x23;
		}
		for (int k = 0; k < CODE_TABLE_SIZE; k++) {
			if (tmp[i] == 0xD099) {
				sendToUart1("s", 1);
			}
			if (tmp[i] > 127 && tmp[i] == code_table[k].utf_8) {
				if (tmp[i] == 57984) {
					sendToUart1("p", 1);
				}
				result[i] = code_table[k].mondeo_ascii;
			}
		}
	}

	if (dataType == 0) {
		clearRds();
		for (int i = 0; i < temp_rds_counter & i < RDS_LENGTH; i++) {
			if (result[i] != 0) {
				radio_rds[i] = result[i];
			}
		}
	} else if (dataType == 1) {
		for (int i = 0; i < MAX_CHAR_COUNT; i++) {
			mp3_folder_name[i] = 0;
		}
		for (int i = 0; i < temp_rds_counter & i < MAX_CHAR_COUNT; i++) {
			if (result[i] != 0) {
				mp3_folder_name[i] = result[i];
			}
		}
	} else if (dataType == 2) {
		mp3ClearFileName();
		for (int i = 0; i < temp_rds_counter & i < MAX_CHAR_COUNT; i++) {
			if (result[i] != 0) {
				mp3_file_name[i] = result[i];
			}
		}
	} else if (dataType == 3) {
		mp3ClearArtistName();
		for (int i = 0; i < temp_rds_counter & i < MAX_CHAR_COUNT; i++) {
			if (result[i] != 0) {
				mp3_artist_name[i] = result[i];
			}
		}
	} else if (dataType == 4) {
		mp3ClearAlbumName();
		for (int i = 0; i < temp_rds_counter & i < MAX_CHAR_COUNT; i++) {
			if (result[i] != 0) {
				mp3_album_name[i] = result[i];
			}
		}
	} else if (dataType == 5) {
		mp3ClearTrackName();
		for (int i = 0; i < temp_rds_counter & i < MAX_CHAR_COUNT; i++) {
			if (result[i] != 0) {
				mp3_track_name[i] = result[i];
			}
		}
	} else if (dataType == 6) {
		clearNaviText();
		for (int i = 0; i < temp_rds_counter & i < MAX_CHAR_COUNT; i++) {
			if (result[i] != 0) {
				navi_text[i] = result[i];
			}
		}
	}
}

void parseCommand(uint8_t data[], int length) {
	//Если приняли что-то похожее на команду
	if (length >= 2) {
		//Перебираем первый символ для определения типа команда
		if (data[0] == 'M') {
			//Значит приняли команду режима
			if (data[1] == '0') {
				mode = MODE_OFF;
			} else if (data[1] == '1') {
				mode = MODE_RADIO;
			} else if (data[1] == '2') {
				mode = MODE_MP3;
			} else if (data[1] == '3') {
				mode = MODE_BLUETOOTH;
			} else if (data[1] == '4') {
				mode = MODE_AUX;
			} else {
				answerError("Error parsing mode!");
			}
		} else if (data[0] == 'R') {
			//Приняли комману для режима Радио
			if (data[1] == 'F') {
				//Команда на установку частоты
				if (length >= 4 && data[2] == 'F') {
					//Для ФМ диапазона
					int l = length - 3;
					char freq[l];
					for (int i = 0; i < l; i++) {
						freq[i] = data[i + 3];
					}
//					float ftemp = atof(freq);
					double temp = strtod(freq, NULL);
					if (temp >= 76.0 && temp <= 108.0) {
						radio_fm_freq = temp;
					} else {
						answerError(
								"Invalid FM frequency format OR frequency out of range 76.0...108.0!");
					}
				} else if (length >= 4 && data[2] == 'A') {
					//Для всех остальных АМ режимов(MW,LW)
					int l = length - 3;
					char freq[l];
					for (int i = 0; i < l; i++) {
						freq[i] = data[i + 3];
					}
					int temp = atoi(freq);
//					double temp = strtod(freq, NULL);
					if (temp >= 153 && temp <= 1620) {
						radio_mw_freq = temp;
					} else {
						answerError(
								"Invalid MW/LW frequency format OR frequency out of range 153...1620!");
					}
				} else {
					answerError("Error parsing radio command!");
				}
			} else if (data[1] == 'C') {
				//Получили номер канала сохраненной радиостанции
				if (length >= 3) {
					int l = length - 2;
					char freq[l];
					for (int i = 0; i < l; i++) {
						freq[i] = data[i + 2];
					}
					uint8_t temp = (uint8_t) strtod(freq, NULL);
					//					double temp = strtod(freq, NULL);
					if (temp > -1) {
						radio_channel = temp;
					} else {
						answerError("Error parsing radio channel!");
					}
				} else {
					answerError("Empty radio channel not allowed!");
				}
			} else if (data[1] == 'T') {
				//Режим ТА
				if (length >= 3) {
					int l = length - 2;
					char freq[l];
					for (int i = 0; i < l; i++) {
						freq[i] = data[i + 2];
					}
					uint8_t temp = (uint8_t) strtod(freq, NULL);
					if (temp > -1 && temp < 2) {
						radio_ta_enabled = temp;
					} else {
						answerError("TA must be 0 OR 1!");
					}
				} else {
					answerError("Empty TA parameter not allowed!");
				}
			} else if (data[1] == 'R' && length >= 2) {
				int l = length - 2;
				if (l <= USART_BUFF_SIZE - 2) {
					int size = l;
					int g = 0;

					for (int i = 0; i < l; i++)
						if (data[i + 2] == 239 && (i + 3) < l
								&& data[i + 3] == 189 && data[i + 4] == 137) {
							size -= 1;
							g = i;
							break;
						}

					uint8_t rds[size];
					for (int i = 0; i < size; i++) {
						rds[i] = 0;
					}
					for (int i = 0; i < l; i++) {
						if (data[i + 2] == 239 && (i + 3) < l
								&& data[i + 3] == 189 && data[i + 4] == 137) {
							if (g > 0) {
								rds[g] = 0x15;
								i += 2;
							}
						} else {
							if (g > 0 && i - g >= 0) {
								rds[i - g] = data[i + 2];
							} else {
								rds[i] = data[i + 2];
							}
						}
					}

					convertFromUtf8(rds, sizeof(rds), 0);

				} else {
					answerError(
							"RDS must be max 8 symbols in ASCII OR max 16 symbols in Unicode!");
				}
			} else if (data[1] == 'M') {
				//Режим радио
				if (length >= 3) {
					int l = length - 2;
					char freq[l];
					for (int i = 0; i < l; i++) {
						freq[i] = data[i + 2];
					}
					uint8_t temp = (uint8_t) strtod(freq, NULL);
					if (temp > -1 && temp < 6) {
						switch (temp) {
						case 0:
							radioMode = FM1;
							break;
						case 1:
							radioMode = FM2;
							break;
						case 2:
							radioMode = FM3;
							break;
						case 3:
							radioMode = FM_AST;
							break;
						case 4:
							radioMode = MW;
							break;
						case 5:
							radioMode = LW;
							break;
						}
					} else {
						answerError("Radio mode must be 0 OR 1!");
					}
				} else {
					answerError("Empty TA parameter not allowed!");
				}
			}
		} else if (data[0] == 'C') {
			//Если это команда свзанная с CD-МР3
			if (data[1] == 'N' && length >= 3) {
				//Номер трека
				int l = length - 2;
				char track_number[l];
				for (int i = 0; i < l; i++) {
					track_number[i] = data[i + 2];
				}
				float temp = atof(track_number);
//				double temp = strtod(track_number, NULL);
				if (temp >= 0 && temp <= 65535) {
					mp3_track_number = (uint16_t) temp;
				} else {
					answerError("Track number must be between 0...65535");
				}

			} else if (data[1] == 'C' && length >= 3) {
				//Общее кол-во треков
				int l = length - 2;
				char track_number[l];
				for (int i = 0; i < l; i++) {
					track_number[i] = data[i + 2];
				}
				float temp = atof(track_number);
//				double temp = strtod(track_number, NULL);
				if (temp >= 0 && temp <= 65535) {
					mp3_track_count = (uint16_t) temp;
				} else {
					answerError("Track count must be between 0...65535");
				}
			} else if (data[1] == 'T' && length >= 3) {
				//Информация из тегов
				if (data[2] == 'P') {
					//Название папки
					int l = length - 3;

					if (l <= USART_BUFF_SIZE - 3) {
						//					int counter = 0;
						uint8_t tmp_data[l];
						for (int i = 0; i < l; i++) {
							tmp_data[i] = data[i + 3];
							//						counter++;
						}

						convertFromUtf8(tmp_data, sizeof(tmp_data), 1);

						//					if (counter > 0 && counter < RDS_LENGTH) {
						//						for (int i = RDS_LENGTH - 1; i >= counter; i--) {
						//							radio_rds[i] = 0;
						//						}
						//					}
					} else {
						answerError("MP3 folder name length must be 0...14!");
					}
				} else if (data[2] == 'F') {
					//Название файла
					int l = length - 3;

					if (l <= USART_BUFF_SIZE - 3) {
						//					int counter = 0;
						uint8_t tmp_data[l];
						for (int i = 0; i < l; i++) {
							tmp_data[i] = data[i + 3];
							//						counter++;
						}

						convertFromUtf8(tmp_data, sizeof(tmp_data), 2);

						//					if (counter > 0 && counter < RDS_LENGTH) {
						//						for (int i = RDS_LENGTH - 1; i >= counter; i--) {
						//							radio_rds[i] = 0;
						//						}
						//					}
					} else {
						answerError("MP3 file name length must be 0...14!");
					}
				} else if (data[2] == 'T') {
					//Название трека из тегов
					int l = length - 3;

					if (l <= USART_BUFF_SIZE - 3) {
						//					int counter = 0;
						uint8_t tmp_data[l];
						for (int i = 0; i < l; i++) {
							tmp_data[i] = data[i + 3];
							//						counter++;
						}

						convertFromUtf8(tmp_data, sizeof(tmp_data), 5);

						//					if (counter > 0 && counter < RDS_LENGTH) {
						//						for (int i = RDS_LENGTH - 1; i >= counter; i--) {
						//							radio_rds[i] = 0;
						//						}
						//					}
					} else {
						answerError("MP3 track name length must be 0...14!");
					}
				} else if (data[2] == 'A') {
					//Название артиста из тегов
					int l = length - 3;

					if (l <= USART_BUFF_SIZE - 3) {
						//					int counter = 0;
						uint8_t tmp_data[l];
						for (int i = 0; i < l; i++) {
							tmp_data[i] = data[i + 3];
							//						counter++;
						}

						convertFromUtf8(tmp_data, sizeof(tmp_data), 3);

						//					if (counter > 0 && counter < RDS_LENGTH) {
						//						for (int i = RDS_LENGTH - 1; i >= counter; i--) {
						//							radio_rds[i] = 0;
						//						}
						//					}
					} else {
						answerError("MP3 artist name length must be 0...14!");
					}
				} else if (data[2] == 'B') {
					//Название альбома из тегов
					int l = length - 3;

					if (l <= USART_BUFF_SIZE - 3) {
						//					int counter = 0;
						uint8_t tmp_data[l];
						for (int i = 0; i < l; i++) {
							tmp_data[i] = data[i + 3];
							//						counter++;
						}

						convertFromUtf8(tmp_data, sizeof(tmp_data), 4);

						//					if (counter > 0 && counter < RDS_LENGTH) {
						//						for (int i = RDS_LENGTH - 1; i >= counter; i--) {
						//							radio_rds[i] = 0;
						//						}
						//					}
					} else {
						answerError("MP3 album name length must be 0...14!");
					}
				} else if (data[2] == 'C') {
					mp3ClearTags();
				} else {
					answerError("Error parsing MP3 TAG nformation!");
				}
			}
		} else if (data[0] == 'V') {
			//Уровни громкости
			if (data[1] == 'M' && length > 2) {
				//Main
				int l = length - 2;
				char volume[l];
				for (int i = 0; i < l; i++) {
					volume[i] = data[i + 2];
				}
				uint8_t temp = (uint8_t) atoi(volume);
				if (temp >= 0 && temp <= 30) {
					main_volume = temp;
				} else {
					answerError("Volume must be between 0...30");
				}
			} else if (data[1] == 'N' && length > 2) {
				//Navi
				int l = length - 2;
				char volume[l];
				for (int i = 0; i < l; i++) {
					volume[i] = data[i + 2];
				}
				uint8_t temp = (uint8_t) atoi(volume);
				if (temp >= 0 && temp <= 30) {
					navi_volume = temp;
				} else {
					answerError("Volume must be between 0...30");
				}
			} else if (data[1] == 'P' && length > 2) {
				//Phone
				int l = length - 2;
				char volume[l];
				for (int i = 0; i < l; i++) {
					volume[i] = data[i + 2];
				}
				uint8_t temp = (uint8_t) atoi(volume);
				if (temp >= 0 && temp <= 30) {
					phone_volume = temp;
				} else {
					answerError("Volume must be between 0...30");
				}
			} else if (data[1] == 'V' && length > 2) {
				//Voice
				int l = length - 2;
				char volume[l];
				for (int i = 0; i < l; i++) {
					volume[i] = data[i + 2];
				}
				uint8_t temp = (uint8_t) atoi(volume);
				if (temp >= 0 && temp <= 30) {
					voice_volume = temp;
				} else {
					answerError("Volume must be between 0...30");
				}
			} else if (data[1] == 'T' && length > 2) {
				//TA
				int l = length - 2;
				char volume[l];
				for (int i = 0; i < l; i++) {
					volume[i] = data[i + 2];
				}
				uint8_t temp = (uint8_t) atoi(volume);
				if (temp >= 0 && temp <= 30) {
					ta_volume = temp;
				} else {
					answerError("Volume must be between 0...30");
				}
			} else {
				answerError("Error parsing VOLUME info!");
			}
		} else if (data[0] == 'N') {
			if (data[1] == 'E') {
				if (length > 2) {
					int l = length - 2;
					char enabled[l];
					for (int i = 0; i < l; i++) {
						enabled[i] = data[i + 2];
					}
					uint8_t temp = (uint8_t) atoi(enabled);
					if (temp == 0 || temp == 1) {
						navi_enabled = temp;
					} else {
						answerError("Navi enable must be 0 OR 1!");
					}
				} else {
					answerError("Navi enable command empty!");
				}
			} else if (data[1] == 'M') {
				if (length > 2) {
					int l = length - 2;
					char enabled[l];
					for (int i = 0; i < l; i++) {
						enabled[i] = data[i + 2];
					}
					uint8_t temp = (uint8_t) atoi(enabled);
					if (temp == 0) {
						navi_mode = NAVI_MODE_DISTANCE_WITH_PROGRESS;
					} else if (temp == 1) {
						navi_mode = NAVI_MODE_ONLY_DISTANCE;
					} else {
						answerError("Navi distance mode must be 0 OR 1!");
					}
				} else {
					answerError("Navi mode command empty!");
				}
			} else if (data[1] == 'D') {
				int l = length - 2;
				char dis_arr[l];
				for (int i = 0; i < l; i++) {
					dis_arr[i] = data[i + 2];
				}
				double temp = strtod(dis_arr, NULL);
				if (temp >= 0 && temp <= 6553.5) {
					navi_full_distance = temp * 10.0;
				} else {
					answerError("Navi full distance must be 0...65535");
				}
			} else if (data[1] == 'B') {
				int l = length - 2;
				char dist[l];
				for (int i = 0; i < l; i++) {
					dist[i] = data[i + 2];
				}
				//					float ftemp = atof(dist);
				double temp = strtod(dist, NULL);
				if (temp >= 0.0 && temp <= 655.35) {
					navi_distance_to_maneuver = temp;
				} else {
					answerError(
							"Navi distance to maneuver must be 0...655.35!");
				}
			} else if (data[1] == 'P') {
				if (length > 2) {
					int l = length - 2;
					char progress_arr[l];
					for (int i = 0; i < l; i++) {
						progress_arr[i] = data[i + 2];
					}
					uint8_t temp = (uint8_t) atoi(progress_arr);
					if (temp >= 0 && temp <= 100) {
						navi_progress = temp;
					} else {
						answerError("Navi progress mode must be 0...100!");
					}
				} else {
					answerError("Navi mode command empty!");
				}
			} else if (data[1] == 'A') {
				if (length > 2) {
					int l = length - 2;
					char enabled[l];
					for (int i = 0; i < l; i++) {
						enabled[i] = data[i + 2];
					}
					uint8_t temp = (uint8_t) atoi(enabled);
					if (temp >= 0 && temp < 57) {
//						navi_mode = NAVI_MODE_DISTANCE_WITH_PROGRESS;
						navi_current_arrow = navi_arrows[temp];
					} else {
						answerError("Navi arrow code must be 0...57!");
					}
				}
			} else if (data[1] == 'T') {
				int l = length - 2;
				if (l <= USART_BUFF_SIZE - 2) {
					uint8_t rds[l];
					for (int i = 0; i < l; i++) {
						rds[i] = data[i + 2];
					}

					convertFromUtf8(rds, sizeof(rds), 6);

				} else {
					answerError(
							"Navi text must be max 8 symbols in ASCII OR max 16 symbols in Unicode!");
				}
			} else {
				answerError("Error parse navi command!");
			}
		} else {
			answerError("UNKNOWN COMMAND!");
		}
	}
}
