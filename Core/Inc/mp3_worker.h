/*
 * mp3_worker.h
 *
 *  Created on: Jul 1, 2020
 *      Author: adiga
 */

#ifndef INC_MP3_WORKER_H_
#define INC_MP3_WORKER_H_



#endif /* INC_MP3_WORKER_H_ */



#include "main.h"
#include <math.h>

extern uint16_t mp3_track_number;
extern uint16_t mp3_track_count;



void sendStandartPackets();
void sendTracksCounterPacket();
void sendTagsPacket();
void sendOneTagPacket(uint16_t packetId, char byte3, char data[]);
void mp3ClearTags();
void mp3ClearFolderName();
void mp3ClearFileName();
void mp3ClearTrackName();
void mp3ClearArtistName();
void mp3ClearAlbumName();
