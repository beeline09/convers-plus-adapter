/*
 * message_parser.h
 *
 *  Команды встроенных режимов адаптера — радио, MP3, навигация, громкости: протокол v2, команда MODE_CMD
 *  (link_v2.h, LINK_MC_*). Тексты приходят в UTF-8 и кодируются в символы приборки здесь.
 *
 *  Created on: 20 июн. 2020 г.
 *      Author: adiga
 */

#ifndef MESSAGE_PARSER_H
#define MESSAGE_PARSER_H

#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <inttypes.h>
#include <wchar.h>

#include "main.h"
#include "codetable.h"
#include "link_v2.h"
#include "radio_worker.h"
#include "volumes_worker.h"
#include "mp3_worker.h"
#include "navi_worker.h"

//Данные команды MODE_CMD без первого байта-команды. Возвращает 0, когда аргументы годятся и применены, 1 - иначе
int modeCommand(const uint8_t *data, uint16_t length);

#endif
