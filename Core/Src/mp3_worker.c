/*
 * mp3_worker.c
 *
 *  Created on: Jul 1, 2020
 *      Author: adiga
 */

#include "mp3_worker.h"
#include "defs.h"
#include "reverse_channel.h"

//const uint8_t mp3StandartPacket1[] = { 0x10, 0x20, 0x30, 0x40, 0x50, 0x60, 0x70, 0x80 };
const uint8_t mp3StandartPacket2[] = { 0x00, 0x00, 0x21, 0x0A, 0x00, 0x00, 0x00,
		0x00 };
const uint8_t mp3StandartPacket3[] = { 0x52, 0x94, 0x4A, 0x20 };
const uint8_t mp3StandartPacket4[] = { 0xC0, 0x22, 0xA5 };
const uint8_t mp3StandartPacket5[] =
		{ 0x01, 0x0F, 0xFF, 0xFF, 0x91, 0xB4, 0x49 };
const uint8_t mp3StandartPacket6[] = { 0x80, 0x4A, 0x00, 0x26, 0x20 };
const uint8_t mp3StandartPacket7[] = { 0x00, 0x0C, 0xE8, 0x18, 0x00 };
const uint8_t mp3StandartPacket8[] = { 0x7F, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00,
		0x00 };

uint8_t mp3TracksCounterPacket[8] = { 0x12, 0xE9, 0x00, 0x78, 0x00, 0x00, 0x00,
		0x00 };

uint32_t mp3LastSendStandartPacket = 0;
uint32_t mp3LastSendCounterPacket = 0;
uint32_t mp3LastSendTagsPacket = 0;

uint16_t mp3_track_number = 0;
uint16_t mp3_track_count = 0;

uint16_t mp3_last_track_number = 0;
uint16_t mp3_last_track_count = 0;
char mp3_last_folder_name[MAX_CHAR_COUNT] = { 0, };
char mp3_last_file_name[MAX_CHAR_COUNT] = { 0, };
char mp3_last_track_name[MAX_CHAR_COUNT] = { 0, };
char mp3_last_album_name[MAX_CHAR_COUNT] = { 0, };
char mp3_last_artist_name[MAX_CHAR_COUNT] = { 0, };

char mp3_folder_name[MAX_CHAR_COUNT] = { 0, };
char mp3_file_name[MAX_CHAR_COUNT] = { 0, };
char mp3_track_name[MAX_CHAR_COUNT] = { 0, };
char mp3_album_name[MAX_CHAR_COUNT] = { 0, };
char mp3_artist_name[MAX_CHAR_COUNT] = { 0, };

void mp3ClearFolderName() {
	for (int i = 0; i < MAX_CHAR_COUNT; i++) {
		mp3_folder_name[i] = 0;
	}
}
void mp3ClearFileName() {
	for (int i = 0; i < MAX_CHAR_COUNT; i++) {
		mp3_file_name[i] = 0;
	}
}
void mp3ClearTrackName() {
	for (int i = 0; i < MAX_CHAR_COUNT; i++) {
		mp3_track_name[i] = 0;
	}
}
void mp3ClearArtistName() {
	for (int i = 0; i < MAX_CHAR_COUNT; i++) {
		mp3_artist_name[i] = 0;
	}
}
void mp3ClearAlbumName() {
	for (int i = 0; i < MAX_CHAR_COUNT; i++) {
		mp3_album_name[i] = 0;
	}
}

void mp3DoWork() {
	if (HAL_GetTick() - mp3LastSendStandartPacket >= 700) {
		sendStandartPackets();
		mp3LastSendStandartPacket = HAL_GetTick();
	}

	if ((mp3_last_track_count != mp3_track_count
			|| mp3_last_track_number != mp3_track_number)
			|| (HAL_GetTick() - mp3LastSendCounterPacket) >= 500) {
		sendTracksCounterPacket();
		mp3LastSendCounterPacket = HAL_GetTick();
		//uint8_t parkData[8] = {0x84, 0x84, 0xEE, 0xEE, 0xAA, 0xEE, 0xEE, 0xAA};
		//sendToCan2(0x131, 8, parkData);
	}

	if ((compareArrays(mp3_last_album_name, mp3_album_name, MAX_CHAR_COUNT) == 0
			|| compareArrays(mp3_last_artist_name, mp3_artist_name,
			MAX_CHAR_COUNT) == 0
			|| compareArrays(mp3_last_file_name, mp3_file_name, MAX_CHAR_COUNT)
					== 0 || compareArrays(mp3_last_folder_name, mp3_folder_name,
			MAX_CHAR_COUNT) == 0
			|| compareArrays(mp3_last_track_name, mp3_track_name,
			MAX_CHAR_COUNT) == 0
			|| (HAL_GetTick() - mp3LastSendTagsPacket) >= 1000)
			//Пока приложение посылает на 0x4C1 своё сообщение (список треков), теги подождут:
			//их первый кадр оборвал бы его
			&& appBusyOn(0x4C1) == 0) {

		sendTagsPacket();
		mp3LastSendTagsPacket = HAL_GetTick();
	}
}

//val tracksCount = tracksCount.getHexValString(4)
//           val currentTrack = trackNumber.getHexValString(4)
//           sendMessage("t2DB 8 12 E9 00 78 ${currentTrack}${tracksCount}")

void sendTracksCounterPacket() {

	//Определяем два байта текущего трека
	mp3TracksCounterPacket[5] = BYTE_0(mp3_track_number);
	mp3TracksCounterPacket[4] = BYTE_1(mp3_track_number);
	//Определяем два байта кол-ва треков
	mp3TracksCounterPacket[7] = BYTE_0(mp3_track_count);
	mp3TracksCounterPacket[6] = BYTE_1(mp3_track_count);

	sendToCan1(0x2DB, 8, mp3TracksCounterPacket);

	mp3_last_track_count = mp3_track_count;
	mp3_last_track_number = mp3_track_number;
}

void sendStandartPackets() {
//	sendToCan1(0x080, 8, mp3StandartPacket1);
	sendToCan1(0x1F1, 8, mp3StandartPacket2);
	sendToCan1(0x4D0, 4, mp3StandartPacket3);
	//2E4: байт 0 — от состояния навигации (naviSourceState), как в main.c, иначе пункт «Отм.проводн.» на приборке мигал
	uint8_t packet4[3] = { naviSourceState(), mp3StandartPacket4[1], mp3StandartPacket4[2] };
	sendToCan1(0x2E4, 3, packet4);
	sendToCan1(0x2D5, 7, mp3StandartPacket5);
	sendToCan1(0x2DA, 5, mp3StandartPacket6);
	sendToCan1(0x1E6, 5, mp3StandartPacket7);
	sendToCan1(0x2DC, 8, mp3StandartPacket8);
}

void sendTagsPacket() {

	sendOneTagPacket(0x4C1, 0x0B, mp3_folder_name);
	sendOneTagPacket(0x4C1, 0x27, mp3_file_name);
	sendOneTagPacket(0x4C1, 0x0C, mp3_track_name);
	sendOneTagPacket(0x4C1, 0x28, mp3_artist_name);
	sendOneTagPacket(0x4C1, 0x08, mp3_album_name);


	for (int i = 0; i < MAX_CHAR_COUNT; i++) {
		mp3_last_album_name[i] = mp3_album_name[i];
		mp3_last_artist_name[i] = mp3_artist_name[i];
		mp3_last_file_name[i] = mp3_file_name[i];
		mp3_last_folder_name[i] = mp3_folder_name[i];
		mp3_last_track_name[i] = mp3_track_name[i];
	}
}

void sendOneTagPacket(uint16_t packetId, char byte3, char data[]) {
	if (data[18] == 0x20) {
		data[18] = 0;
	}


	uint8_t tmp1[8] = { 0x10, 0x10, byte3, data[0], data[1], data[2], data[3],
			data[4] };
	uint8_t tmp2[8] = { 0x21, data[5], data[6], data[7], data[8], data[9],
			data[10], data[11] };
	uint8_t tmp3[8] = { 0x22, data[12], data[13], data[14], data[15], data[16], data[17], data[18] };

	sendToCan1(packetId, 8, tmp1);
	sendToCan1(packetId, 8, tmp2);
	sendToCan1(packetId, 8, tmp3);

}

//1 - одинаковы, 0 - отличаются
int compareArrays(const char a[], const char b[], int n) {
	for (int i = 0; i < n; i++) {
		if (a[i] != b[i])
			return 0;
	}
	return 1;
}

void mp3ClearTags(){
	for (int i = 0; i < MAX_CHAR_COUNT; i++) {
		mp3_album_name[i] = 0;
		mp3_artist_name[i] = 0;
		mp3_file_name[i] = 0;
		mp3_folder_name[i] = 0;
		mp3_track_name[i] = 0;
	}
}
