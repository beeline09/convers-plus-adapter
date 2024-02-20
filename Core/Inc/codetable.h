#include  "main.h"

#define CODE_TABLE_SIZE 277

typedef struct code{
	uint16_t utf_8;
	uint8_t mondeo_ascii;
};

extern const struct code code_table[CODE_TABLE_SIZE];
