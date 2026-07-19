#ifndef __BUZZER_H
#define __BUZZER_H

#include <stdint.h>

void buzzer_init(void);
void buzzer_tone(uint16_t freq);
void buzzer_off(void);
void buzzer_alert_success(void);
void buzzer_play_song(const uint16_t *note_freq, const uint16_t *note_delay, uint16_t note_count);

#endif