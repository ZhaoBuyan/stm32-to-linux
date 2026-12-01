/**
 * @file    gfx.h
 * @brief   Small RGB565 drawing library (framebuffer agnostic).
 *
 * The same renderer draws into the SDRAM LTDC framebuffer on the target and
 * into a malloc'ed buffer in the host tests, so the UI can be screenshot
 * tested without hardware.
 */
#ifndef GFX_H
#define GFX_H

#include <stdint.h>

#include "font.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RGB565(r, g, b) \
    ((uint16_t)((((uint16_t)(r) & 0xF8U) << 8) | (((uint16_t)(g) & 0xFCU) << 3) | (((uint16_t)(b) & 0xF8U) >> 3)))

#define COL_BG RGB565(11, 18, 32)
#define COL_PANEL RGB565(22, 35, 58)
#define COL_PANEL_HI RGB565(30, 47, 76)
#define COL_LINE RGB565(45, 66, 99)
#define COL_TEXT RGB565(229, 231, 235)
#define COL_DIM RGB565(147, 163, 184)
#define COL_ACCENT RGB565(34, 211, 238)
#define COL_GREEN RGB565(34, 197, 94)
#define COL_AMBER RGB565(245, 158, 11)
#define COL_RED RGB565(239, 68, 68)
#define COL_WHITE RGB565(255, 255, 255)

typedef struct {
    uint16_t *pixels;
    int      width;
    int      height;
} gfx_canvas_t;

void gfx_clear(gfx_canvas_t *c, uint16_t color);
void gfx_pixel(gfx_canvas_t *c, int x, int y, uint16_t color);
void gfx_fill(gfx_canvas_t *c, int x, int y, int w, int h, uint16_t color);
void gfx_outline(gfx_canvas_t *c, int x, int y, int w, int h, uint16_t color);
void gfx_hline(gfx_canvas_t *c, int x, int y, int w, uint16_t color);
void gfx_line(gfx_canvas_t *c, int x0, int y0, int x1, int y1, uint16_t color);

/** Draw UTF-8 text; @return advance width in pixels (0 when text is empty). */
int gfx_text(gfx_canvas_t *c, int x, int y, const char *text, uint16_t color,
             const font_pair_t *font, uint8_t scale);

int gfx_text_width(const char *text, const font_pair_t *font, uint8_t scale);
void gfx_text_center(gfx_canvas_t *c, int cx, int y, const char *text, uint16_t color,
                     const font_pair_t *font, uint8_t scale);

/** Draw a rounded-looking card (filled rect plus top accent line). */
void gfx_card(gfx_canvas_t *c, int x, int y, int w, int h, uint16_t fill, uint16_t accent);

/** Horizontal bar graph, value 0..100. */
void gfx_bar(gfx_canvas_t *c, int x, int y, int w, int h, uint8_t value,
             uint16_t bg, uint16_t fg);

#ifdef __cplusplus
}
#endif

#endif /* GFX_H */
