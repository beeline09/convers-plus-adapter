/*
 * defs.h
 *
 *  Created on: 15 июл. 2020 г.
 *      Author: adiga
 */

#ifndef INC_DEFS_H_
#define INC_DEFS_H_



#endif /* INC_DEFS_H_ */

#include <stdint.h>

#define BYTE_0(n) ((uint8_t)((n) & (uint8_t)0xFF)) /*!< Returns the low byte of the 16-bit value */
#define BYTE_1(n) ((uint8_t)(BYTE_0((n) >> (uint8_t)8))) /*!< Returns the second byte of the 16-bit value */

#define RDS_LENGTH 8
#define MAX_CHAR_COUNT 19

extern uint32_t absolute(uint32_t x);

//Radio
extern enum RADIO_MODE{
	FM1, FM2, FM3, FM_AST, MW, LW
} radioMode;

extern void radioDoWork();


extern double radio_fm_freq;
extern int radio_mw_freq;
extern int radio_channel;
extern char radio_rds[RDS_LENGTH];
extern int radio_ta_enabled;


//Navi
extern int navi_enabled;
extern enum NAVI_MODE{
	NAVI_MODE_DISTANCE_WITH_PROGRESS,
	NAVI_MODE_ONLY_DISTANCE
} navi_mode;
extern double navi_distance_to_maneuver;
extern double navi_full_distance;
extern uint8_t navi_progress;

typedef struct navi_arrow{
	uint8_t byte1;
	uint8_t byte2;
};

extern const struct navi_arrow navi_arrows[57];

extern struct navi_arrow navi_current_arrow;

extern char navi_text[RDS_LENGTH];

extern int isNaviTextEmpty();
extern void clearNaviText();
extern int isNaviEnabled();
extern void naviDoWork(void);

//MP3
extern char mp3_folder_name[MAX_CHAR_COUNT];
extern char mp3_file_name[MAX_CHAR_COUNT];
extern char mp3_track_name[MAX_CHAR_COUNT];
extern char mp3_album_name[MAX_CHAR_COUNT];
extern char mp3_artist_name[MAX_CHAR_COUNT];

extern char mp3_last_folder_name[MAX_CHAR_COUNT];
extern char mp3_last_file_name[MAX_CHAR_COUNT];
extern char mp3_last_track_name[MAX_CHAR_COUNT];
extern char mp3_last_album_name[MAX_CHAR_COUNT];
extern char mp3_last_artist_name[MAX_CHAR_COUNT];
extern void mp3DoWork();
extern int compareArrays(uint8_t a[], uint8_t b[], int n);

//Volumes
extern void volumesDoWork();
extern int main_volume;
extern int navi_volume;
extern int ta_volume;
extern int voice_volume;
extern int phone_volume;

//AUX
extern void auxDoWork();

//Main
extern void mainDoWork(int isOff);
