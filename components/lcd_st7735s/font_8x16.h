#ifndef __FONT_8X16_H
#define __FONT_8X16_H

#include <stdint.h>

#define FONT_WIDTH    8
#define FONT_HEIGHT   16
#define FONT_START    32
#define FONT_END      126
#define FONT_COUNT    (FONT_END - FONT_START + 1)

extern const uint8_t font_8x16[FONT_COUNT][FONT_HEIGHT];

#endif