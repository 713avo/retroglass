#ifndef VTERM_H
#define VTERM_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <pthread.h>
#include "font8x16.h"

#define VTERM_MAX_COLS 132
#define VTERM_MAX_ROWS 50
#define VTERM_SCROLLBACK_LINES 2000

#define VT_ATTR_BOLD      0x01
#define VT_ATTR_DIM       0x02
#define VT_ATTR_UNDERLINE 0x04
#define VT_ATTR_BLINK     0x08
#define VT_ATTR_REVERSE   0x10

/* Packed terminal color encoding:
 *   0x00000000               = Default terminal phosphor fg/bg (neutral monochrome luminance)
 *   0x01000000 | (idx & 0xF) = Classic 16-color ANSI index
 *   0x02000000 | 0x00RRGGBB  = Exact 24-bit RGB (xterm-256 & 24-bit TrueColor) */
#define VT_COLOR_DEFAULT      0x00000000u
#define VT_COLOR_KIND_MASK    0xFF000000u
#define VT_COLOR_KIND_ANSI    0x01000000u
#define VT_COLOR_KIND_RGB     0x02000000u
#define VT_COLOR_ANSI(i)      (VT_COLOR_KIND_ANSI | ((uint32_t)(i) & 0x0Fu))
#define VT_COLOR_RGB(r, g, b) (VT_COLOR_KIND_RGB  | (((uint32_t)(r) & 0xFFu) << 16) \
                                                  | (((uint32_t)(g) & 0xFFu) << 8)  \
                                                  |  ((uint32_t)(b) & 0xFFu))

typedef struct {
    uint32_t cp;
    uint32_t fg;
    uint32_t bg;
    uint8_t  attrs;
} vt_cell_t;

typedef void (*vterm_reply_fn)(void *userdata, const uint8_t *data, size_t len);

typedef struct {
    int cols;
    int rows;

    vt_cell_t cells[VTERM_MAX_ROWS][VTERM_MAX_COLS];
    vt_cell_t alt_cells[VTERM_MAX_ROWS][VTERM_MAX_COLS];
    bool alt_screen;

    /* Scrollback ring buffer */
    vt_cell_t *sb_cells;  /* [VTERM_SCROLLBACK_LINES * VTERM_MAX_COLS] */
    int sb_head;          /* Next write index (0..VTERM_SCROLLBACK_LINES-1) */
    int sb_count;         /* Valid lines stored (0..VTERM_SCROLLBACK_LINES) */
    int view_offset;      /* Lines scrolled back from live screen (0 = live) */
    uint64_t total_lines_scrolled; /* Monotonic line counter for LA30 continuous paper */

    int cur_x, cur_y;
    int saved_x, saved_y;
    uint32_t fg, bg;
    uint32_t saved_fg, saved_bg;
    uint8_t  attrs, saved_attrs;

    int scroll_top, scroll_bot;
    bool cursor_visible;
    bool autowrap;
    bool app_cursor_keys; /* DECCKM ?1h */
    bool pending_wrap;
    bool g0_dec_gfx;      /* ESC ( 0 */

    /* Parser state */
    int state;
    int csi_params[16];
    int csi_nparams;
    bool csi_priv;
    uint32_t utf8_cp;
    int utf8_rem;

    /* Bell flash countdown */
    uint32_t bell_ticks;

    /* Reply callback (for DSR ESC[6n], DA) */
    vterm_reply_fn reply_fn;
    void *reply_ud;

    bool dirty;
    pthread_mutex_t lock;
} vterm_t;

void vterm_init(vterm_t *vt, int cols, int rows, vterm_reply_fn reply_fn, void *reply_ud);
void vterm_destroy(vterm_t *vt);
void vterm_reset(vterm_t *vt);
void vterm_feed(vterm_t *vt, const uint8_t *data, size_t len);
void vterm_scroll_view(vterm_t *vt, int delta_lines);
void vterm_scroll_to_bottom(vterm_t *vt);
int  vterm_get_view_offset(vterm_t *vt, int *out_total);
void vterm_get_paper_state(vterm_t *vt, double *out_paper_line, float *out_head_col, bool *out_at_live);

/* Render cells into a hi-res RGBA8 buffer of size (cols*16) * (rows*32) * 4 bytes.
 * blink_phase toggles cursor and blink-attribute visibility. */
void vterm_render_rgba(vterm_t *vt, uint8_t *rgba_out, bool blink_on, font_style_t font_style);

#endif
