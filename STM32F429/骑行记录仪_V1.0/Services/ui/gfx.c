#include "gfx.h"

#include <string.h>

const uint8_t *font_lookup(const font_t *f, uint32_t cp)
{
    uint16_t lo = 0U;
    uint16_t hi = (uint16_t)(f->count - 1U);

    if ((f == NULL) || (f->count == 0U) || (cp > 0xFFFFU)) {
        return NULL;
    }
    while (lo <= hi) {
        uint16_t mid = (uint16_t)(lo + (uint16_t)((hi - lo) / 2U));

        if (f->index[mid].cp == (uint16_t)cp) {
            return &f->blob[f->index[mid].offset];
        }
        if (f->index[mid].cp < (uint16_t)cp) {
            lo = (uint16_t)(mid + 1U);
        } else {
            if (mid == 0U) {
                break;
            }
            hi = (uint16_t)(mid - 1U);
        }
    }
    return NULL;
}

uint32_t utf8_next(const char **s)
{
    const uint8_t *p = (const uint8_t *)*s;
    uint32_t cp;

    if (p == NULL || *p == 0U) {
        return 0U;
    }
    if (p[0] < 0x80U) {
        *s += 1;
        return p[0];
    }
    if ((p[0] & 0xE0U) == 0xC0U) {
        if ((p[1] & 0xC0U) != 0x80U) {
            *s += 1;
            return '?';
        }
        cp = ((uint32_t)(p[0] & 0x1FU) << 6) | (uint32_t)(p[1] & 0x3FU);
        *s += 2;
        return cp;
    }
    if ((p[0] & 0xF0U) == 0xE0U) {
        if (((p[1] & 0xC0U) != 0x80U) || ((p[2] & 0xC0U) != 0x80U)) {
            *s += 1;
            return '?';
        }
        cp = ((uint32_t)(p[0] & 0x0FU) << 12) | ((uint32_t)(p[1] & 0x3FU) << 6) |
             (uint32_t)(p[2] & 0x3FU);
        *s += 3;
        return cp;
    }
    *s += 1;
    return '?';
}

void gfx_clear(gfx_canvas_t *c, uint16_t color)
{
    int i;

    for (i = 0; i < c->width * c->height; i++) {
        c->pixels[i] = color;
    }
}

void gfx_pixel(gfx_canvas_t *c, int x, int y, uint16_t color)
{
    if ((x < 0) || (y < 0) || (x >= c->width) || (y >= c->height)) {
        return;
    }
    c->pixels[y * c->width + x] = color;
}

void gfx_fill(gfx_canvas_t *c, int x, int y, int w, int h, uint16_t color)
{
    int yy;

    if ((w <= 0) || (h <= 0)) {
        return;
    }
    if (x < 0) {
        w += x;
        x = 0;
    }
    if (y < 0) {
        h += y;
        y = 0;
    }
    if ((x + w) > c->width) {
        w = c->width - x;
    }
    if ((y + h) > c->height) {
        h = c->height - y;
    }
    for (yy = y; yy < (y + h); yy++) {
        int xx;

        for (xx = x; xx < (x + w); xx++) {
            c->pixels[yy * c->width + xx] = color;
        }
    }
}

void gfx_hline(gfx_canvas_t *c, int x, int y, int w, uint16_t color)
{
    gfx_fill(c, x, y, w, 1, color);
}

void gfx_outline(gfx_canvas_t *c, int x, int y, int w, int h, uint16_t color)
{
    gfx_fill(c, x, y, w, 1, color);
    gfx_fill(c, x, y + h - 1, w, 1, color);
    gfx_fill(c, x, y, 1, h, color);
    gfx_fill(c, x + w - 1, y, 1, h, color);
}

void gfx_line(gfx_canvas_t *c, int x0, int y0, int x1, int y1, uint16_t color)
{
    int dx = (x1 > x0) ? (x1 - x0) : (x0 - x1);
    int dy = (y1 > y0) ? (y1 - y0) : (y0 - y1);
    int sx = (x0 < x1) ? 1 : -1;
    int sy = (y0 < y1) ? 1 : -1;
    int err = dx - dy;

    for (;;) {
        gfx_pixel(c, x0, y0, color);
        if ((x0 == x1) && (y0 == y1)) {
            break;
        }
        {
            int e2 = 2 * err;

            if (e2 > -dy) {
                err -= dy;
                x0 += sx;
            }
            if (e2 < dx) {
                err += dx;
                y0 += sy;
            }
        }
    }
}

static int draw_glyph(gfx_canvas_t *c, int x, int y, const uint8_t *bits,
                      int gw, int gh, int stride, int scale, uint16_t color)
{
    int yy;

    for (yy = 0; yy < gh; yy++) {
        int xx;

        for (xx = 0; xx < gw; xx++) {
            if ((bits[yy * stride + (xx >> 3)] & (0x80U >> (xx & 7))) != 0U) {
                gfx_fill(c, x + xx * scale, y + yy * scale, scale, scale, color);
            }
        }
    }
    return gw * scale;
}

int gfx_text(gfx_canvas_t *c, int x, int y, const char *text, uint16_t color,
             const font_pair_t *font, uint8_t scale)
{
    const char *p = text;
    int cx = x;

    if (scale == 0U) {
        scale = 1U;
    }
    while ((p != NULL) && (*p != '\0')) {
        uint32_t cp = utf8_next(&p);
        const font_t *f = (cp < 0x80U) ? font->latin : font->cjk;
        const uint8_t *bits;

        if (cp == 0U) {
            break;
        }
        bits = font_lookup(f, cp);
        if (bits == NULL) {
            bits = font_lookup(f, '?');
        }
        if (bits == NULL) {
            cx += 8 * scale;
            continue;
        }
        cx += draw_glyph(c, cx, y, bits, f->width, f->height, f->stride, scale, color);
    }
    return cx - x;
}

int gfx_text_width(const char *text, const font_pair_t *font, uint8_t scale)
{
    const char *p = text;
    int w = 0;

    if (scale == 0U) {
        scale = 1U;
    }
    while ((p != NULL) && (*p != '\0')) {
        uint32_t cp = utf8_next(&p);
        const font_t *f = (cp < 0x80U) ? font->latin : font->cjk;

        if (cp == 0U) {
            break;
        }
        w += f->width * scale;
    }
    return w;
}

void gfx_text_center(gfx_canvas_t *c, int cx, int y, const char *text, uint16_t color,
                     const font_pair_t *font, uint8_t scale)
{
    int w = gfx_text_width(text, font, scale);

    (void)gfx_text(c, cx - w / 2, y, text, color, font, scale);
}

void gfx_card(gfx_canvas_t *c, int x, int y, int w, int h, uint16_t fill, uint16_t accent)
{
    gfx_fill(c, x, y, w, h, fill);
    gfx_hline(c, x, y, w, accent);
}

void gfx_bar(gfx_canvas_t *c, int x, int y, int w, int h, uint8_t value,
             uint16_t bg, uint16_t fg)
{
    int filled = (value > 100U) ? w : (w * (int)value) / 100;

    gfx_fill(c, x, y, w, h, bg);
    if (filled > 0) {
        gfx_fill(c, x, y, filled, h, fg);
    }
}
