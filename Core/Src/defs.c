/*
 * defs.c
 *
 *  Created on: 15 июл. 2020 г.
 *      Author: adiga
 */
#include "defs.h"


uint32_t absolute(uint32_t x) {
	if (x >= 0) {
		return x;
	} else {
		return -x;
	}
}
