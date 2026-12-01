/**
 * @file    bsp_lcd.h
 * @brief   LTDC + 7" RGB panel (EBF410258, 800x480) bring-up.
 */
#ifndef BSP_LCD_H
#define BSP_LCD_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Clock, GPIO, LTDC, layer; leaves backlight off. */
bool lcd_init(void);

/** Panel display enable + backlight. */
void lcd_backlight(bool on);

/** Current back buffer to render into (double buffering). */
uint16_t *lcd_draw_buffer(void);

/** Show the buffer just rendered, then switch the draw buffer. */
void lcd_present(void);

#ifdef __cplusplus
}
#endif

#endif /* BSP_LCD_H */
