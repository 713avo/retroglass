#ifndef FONT8X16_H
#define FONT8X16_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    FONT_STYLE_VT430  = 0, /* Crisp modern 16x32 (2x 8x16) VT-430 Neonlights bitmap font */
    FONT_STYLE_VT100  = 1, /* DEC VT100 half-dot stretched crisp CRT style */
    FONT_STYLE_VT220  = 2, /* DEC VT220/VT240 warm half-dot stretched style */
    FONT_STYLE_VT52   = 3, /* DEC VT52 1975 discrete dot-matrix scanline style */
    FONT_STYLE_VT05   = 4, /* DEC VT05 1970 uppercase dot-matrix glass-TTY style */
    FONT_STYLE_LA30   = 5, /* DEC LA30 1970 uppercase 5x7 impact dot-matrix printer */
    FONT_STYLE_AMIGA  = 6  /* Commodore Amiga 500 / Workbench 1.3 Topaz 8 serif bitmap */
} font_style_t;

/* Enable/disable authentic 1970 uppercase-only folding on VT05/LA30 (default: true). */
void font_set_force_uppercase(bool enable);

/* Fill out_rows[16] with the raw 8x16 bitmap (MSB = leftmost pixel). */
void font8x16_get_glyph(uint32_t codepoint, uint8_t out_rows[16]);

/* Fill out_rows[16] with system-installed Amiga Topaz 8 (via Fontconfig) if available,
 * otherwise falling back cleanly to the built-in 8x16 bitmap font. */
void font8x16_get_amiga_glyph(uint32_t codepoint, uint8_t out_rows[16]);

/* Render a hi-res 16x32 coverage map (0..255 per pixel) for a Unicode codepoint
 * using the authentic per-terminal DEC phosphor/dot-stretching style. */
void font16x32_render_cell(uint32_t codepoint, font_style_t style,
                           bool underline, uint8_t alpha[32][16]);

#endif
