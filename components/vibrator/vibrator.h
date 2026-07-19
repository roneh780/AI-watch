#ifndef __VIBRATOR_H
#define __VIBRATOR_H

#include <stdint.h>

void vibrator_init(void);
void vibrator_once(uint16_t ms);
void vibrator_alert(void);

#endif