#ifndef __LCD_ST7735S_H
#define __LCD_ST7735S_H

#include <stdint.h>

#define LCD_WIDTH  128
#define LCD_HEIGHT 160

void lcd_init(void);
void lcd_fill(uint16_t color);
void lcd_draw_point(uint16_t x, uint16_t y, uint16_t color);
void lcd_draw_area(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1, uint16_t *data);
void lcd_set_dir(uint8_t dir);
void lcd_backlight_on(void);
void lcd_backlight_off(void);

void lcd_draw_char(uint16_t x, uint16_t y, char ch, uint16_t color, uint16_t bg_color);
void lcd_draw_string(uint16_t x, uint16_t y, const char *str, uint16_t color, uint16_t bg_color);
void lcd_test_display(void);

#endif