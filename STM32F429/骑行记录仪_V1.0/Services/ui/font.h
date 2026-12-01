/**
 * @file    font.h
 * @brief   Bitmap fonts and UTF-8 helpers for the RGB565 UI.
 */
#ifndef FONT_H
#define FONT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint16_t cp;
    uint16_t offset; /**< byte offset inside font_t::blob */
} glyph_index_t;

typedef struct {
    uint8_t  width;
    uint8_t  height;
    uint8_t  stride; /**< bytes per row */
    uint8_t  cjk;    /**< 1 for full width glyphs */
    const uint8_t      *blob;
    const glyph_index_t *index;
    uint16_t count;
} font_t;

extern const font_t font_16;       /**< 16x16 CJK + full-width punctuation */
extern const font_t font_ascii16;  /**< 8x16 ASCII */
extern const font_t font_digits32; /**< 32x48 digits, '.', ':', '-', '/', '%' */

typedef struct {
    const font_t *latin;
    const font_t *cjk;
} font_pair_t;

/** @return glyph bitmap, or NULL when the codepoint is not in the font. */
const uint8_t *font_lookup(const font_t *f, uint32_t cp);

/** Decode one UTF-8 codepoint and advance *s. Invalid bytes return '?'. */
uint32_t utf8_next(const char **s);

#ifdef __cplusplus
}
#endif

#endif /* FONT_H */
