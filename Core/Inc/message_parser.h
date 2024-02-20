#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <inttypes.h>
#include <wchar.h>

#include "main.h"
#include "codetable.h"
#include "radio_worker.h"
#include "volumes_worker.h"
#include "mp3_worker.h"
#include "navi_worker.h"

extern void parseCommand(uint8_t data[], int length);

uint16_t temp_rds[RDS_LENGTH];

void convertFromUtf8(uint8_t data[], uint8_t length, int dataType);
