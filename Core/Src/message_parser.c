/*
 * message_parser.c
 *
 *  Команды встроенных режимов адаптера: радио, MP3, навигация, громкости. Протокол v2, команда MODE_CMD:
 *  первый байт данных - команда (LINK_MC_*), за ним аргументы - числа младшим байтом вперёд и тексты в UTF-8.
 *  Тексты кодируются в символы приборки здесь.
 *
 *  Created on: 20 июн. 2020 г.
 *      Author: adiga
 */

#include "message_parser.h"

/**
 * Кодирует текст приложения (UTF-8) в символы приборки. Возвращает число символов, они - в result,
 * а дальше в result нули. Неизвестные символы становятся решёткой
 */
static int encodeText(const uint8_t data[], uint8_t length, uint8_t result[]) {
	uint32_t tmp[USART_BUFF_SIZE];

	if (length > USART_BUFF_SIZE) {
		length = USART_BUFF_SIZE;
	}
	for (int i = 0; i < length; i++) {
		tmp[i] = 0;
		result[i] = 0;
	}
	int counter = length;
	int count = 0;
	while (counter != 0 && count < length) {
		int pos = length - counter;
		if (data[pos] <= 127) {
			tmp[count] = data[pos];
		} else if (pos + 1 < length) {
			uint8_t byte1 = data[pos];
			uint8_t byte2 = data[pos + 1];

			uint16_t bt = (byte2 | (uint16_t) (byte1) << 8);

			tmp[count] = bt;
			counter--;
		} else {
			tmp[count] = data[pos];
		}

		count++;
		counter--;
	}

	for (int i = 0; i < length; i++) {
		if (tmp[i] <= 127) {
			result[i] = tmp[i];
		} else {
			result[i] = 0x23;
		}
		for (int k = 0; k < CODE_TABLE_SIZE; k++) {
			if (tmp[i] > 127 && tmp[i] == code_table[k].utf_8) {
				result[i] = code_table[k].mondeo_ascii;
			}
		}
	}
	return count;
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

static void convertFromUtf8(const uint8_t data[], uint8_t length, int dataType) {
	uint8_t result[USART_BUFF_SIZE];
	int count = encodeText(data, length, result);

	if (dataType == 0) {
		clearRds();
		for (int i = 0; i < count && i < RDS_LENGTH; i++) {
			if (result[i] != 0) {
				radio_rds[i] = result[i];
			}
		}
	} else if (dataType == 1) {
		for (int i = 0; i < MAX_CHAR_COUNT; i++) {
			mp3_folder_name[i] = 0;
		}
		for (int i = 0; i < count && i < MAX_CHAR_COUNT; i++) {
			if (result[i] != 0) {
				mp3_folder_name[i] = result[i];
			}
		}
	} else if (dataType == 2) {
		mp3ClearFileName();
		for (int i = 0; i < count && i < MAX_CHAR_COUNT; i++) {
			if (result[i] != 0) {
				mp3_file_name[i] = result[i];
			}
		}
	} else if (dataType == 3) {
		mp3ClearArtistName();
		for (int i = 0; i < count && i < MAX_CHAR_COUNT; i++) {
			if (result[i] != 0) {
				mp3_artist_name[i] = result[i];
			}
		}
	} else if (dataType == 4) {
		mp3ClearAlbumName();
		for (int i = 0; i < count && i < MAX_CHAR_COUNT; i++) {
			if (result[i] != 0) {
				mp3_album_name[i] = result[i];
			}
		}
	} else if (dataType == 5) {
		mp3ClearTrackName();
		for (int i = 0; i < count && i < MAX_CHAR_COUNT; i++) {
			if (result[i] != 0) {
				mp3_track_name[i] = result[i];
			}
		}
	} else if (dataType == 6) {
		//Строка навигации такой же короткая, как RDS: лишнее не влезает
		clearNaviText();
		for (int i = 0; i < count && i < RDS_LENGTH; i++) {
			if (result[i] != 0) {
				navi_text[i] = result[i];
			}
		}
	}
}

/**
 * Аргумент-число: length байтов, младший первым; границу сверху проверяет вызывающий
 */
static uint32_t readUint(const uint8_t *data, uint16_t length) {
	uint32_t value = 0;
	for (uint16_t i = 0; i < length && i < 4; i++) {
		value |= (uint32_t) data[i] << (8 * i);
	}
	return value;
}

//Короткая строка - RDS или навигация: не больше стольких байтов UTF-8
#define TEXT_MAX 62

//Текст RDS: символ U+FF89 (ｉ) занимает в UTF-8 три байта, а на приборке это один знак 0x15
static void setRds(const uint8_t data[], uint16_t length) {
	if (length == 0) {
		clearRds();
		return;
	}
	uint8_t rds[TEXT_MAX];
	uint16_t size = 0;
	for (uint16_t i = 0; i < length && size < TEXT_MAX; i++) {
		if (i + 2 < length && data[i] == 239 && data[i + 1] == 189 && data[i + 2] == 137) {
			rds[size++] = 0x15;
			i += 2;
		} else {
			rds[size++] = data[i];
		}
	}
	convertFromUtf8(rds, (uint8_t) size, 0);
}

int modeCommand(const uint8_t *data, uint16_t length) {
	if (length == 0) {
		return 1;
	}
	uint8_t command = data[0];
	const uint8_t *arg = data + 1;
	uint16_t n = (uint16_t) (length - 1);
	uint32_t value = readUint(arg, n);
	switch (command) {
	case LINK_MC_RADIO_BAND:
		if (n != 1 || value > 5) {
			return 1;
		}
		switch (value) {
		case 0: radioMode = FM1; break;
		case 1: radioMode = FM2; break;
		case 2: radioMode = FM3; break;
		case 3: radioMode = FM_AST; break;
		case 4: radioMode = MW; break;
		default: radioMode = LW; break;
		}
		return 0;
	case LINK_MC_RADIO_TA:
		if (n != 1 || value > 1) {
			return 1;
		}
		radio_ta_enabled = (int) value;
		return 0;
	case LINK_MC_RADIO_STATION:
		if (n != 2) {
			return 1;
		}
		radio_channel = (int) value;
		return 0;
	case LINK_MC_RADIO_FM:
		if (n != 2 || value < 7600 || value > 10800) {
			return 1;
		}
		radio_fm_x100 = value;
		return 0;
	case LINK_MC_RADIO_AM:
		if (n != 2 || value < 153 || value > 1620) {
			return 1;
		}
		radio_mw_freq = (int) value;
		return 0;
	case LINK_MC_RADIO_RDS:
		if (n > TEXT_MAX) {
			return 1;
		}
		setRds(arg, n);
		return 0;
	case LINK_MC_MP3_TRACK:
		if (n != 2) {
			return 1;
		}
		mp3_track_number = (uint16_t) value;
		return 0;
	case LINK_MC_MP3_TRACKS:
		if (n != 2) {
			return 1;
		}
		mp3_track_count = (uint16_t) value;
		return 0;
	case LINK_MC_MP3_TEXT:
		//Вид текста: 0 папка, 1 файл, 2 трек, 3 исполнитель, 4 альбом; самого текста - до 61 байта
		if (n < 1 || arg[0] > 4 || n - 1 > USART_BUFF_SIZE - 3) {
			return 1;
		}
		//Вид текста в команде: 0 папка, 1 файл, 2 трек, 3 исполнитель, 4 альбом; внутри - папка, файл, исполнитель, альбом, трек
		static const uint8_t kinds[5] = { 1, 2, 5, 3, 4 };
		convertFromUtf8(arg + 1, (uint8_t) (n - 1), kinds[arg[0]]);
		return 0;
	case LINK_MC_MP3_TAGS_CLEAR:
		if (n != 0) {
			return 1;
		}
		mp3ClearTags();
		return 0;
	case LINK_MC_NAV_ENABLED:
		if (n != 1 || value > 1) {
			return 1;
		}
		navi_enabled = (int) value;
		return 0;
	case LINK_MC_NAV_MODE:
		//При NAVI_MILES_MODES режимы 2 и 3 - это 0 и 1 с милями: старший бит уходит в блок навигации
		if (n != 1) {
			return 1;
		}
		{
			int32_t mode = (int32_t) value;
			uint8_t miles = 0;
#ifdef NAVI_MILES_MODES
			if (mode == 2 || mode == 3) {
				miles = 1;
				mode -= 2;
			}
#endif
			if (mode == 0) {
				navi_mode = NAVI_MODE_DISTANCE_WITH_PROGRESS;
				navi_miles = miles;
			} else if (mode == 1) {
				navi_mode = NAVI_MODE_ONLY_DISTANCE;
				navi_miles = miles;
			} else {
				return 1;
			}
		}
		return 0;
	case LINK_MC_NAV_DISTANCE:
		if (n != 2) {
			return 1;
		}
		navi_distance_x100 = value;
		return 0;
	case LINK_MC_NAV_FULL:
		if (n != 2) {
			return 1;
		}
		navi_full_distance_x10 = value;
		return 0;
	case LINK_MC_NAV_PROGRESS:
		if (n != 1 || value > 100) {
			return 1;
		}
		navi_progress = (uint8_t) value;
		return 0;
	case LINK_MC_NAV_ARROW:
		if (n != 1 || value >= 57) {
			return 1;
		}
		navi_current_arrow = navi_arrows[value];
		return 0;
	case LINK_MC_NAV_TEXT:
		if (n > TEXT_MAX) {
			return 1;
		}
		if (n == 0) {
			clearNaviText();
		} else {
			//Строка навигации такой же короткая, как RDS: лишнее не влезает
			convertFromUtf8(arg, (uint8_t) n, 6);
		}
		return 0;
	case LINK_MC_VOLUME_MAIN:
	case LINK_MC_VOLUME_NAV:
	case LINK_MC_VOLUME_PHONE:
	case LINK_MC_VOLUME_VOICE:
	case LINK_MC_VOLUME_TA:
		if (n != 1 || value > 30) {
			return 1;
		}
		{
			int *volume = command == LINK_MC_VOLUME_MAIN ? &main_volume
					: command == LINK_MC_VOLUME_NAV ? &navi_volume
					: command == LINK_MC_VOLUME_PHONE ? &phone_volume
					: command == LINK_MC_VOLUME_VOICE ? &voice_volume : &ta_volume;
			*volume = (int) value;
		}
		return 0;
	default:
		return 1;
	}
}
