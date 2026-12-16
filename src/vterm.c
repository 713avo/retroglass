#include "vterm.h"
#include "font8x16.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

enum {
    ST_NORMAL = 0,
    ST_ESC,
    ST_CSI,
    ST_OSC,
    ST_ESC_CHARSET
};

/* Classic 16-color ANSI palette (R, G, B); neutral grays/whites have zero chroma
 * so the CRT shader tints them with the active terminal's primary phosphor color. */
static const uint8_t k_ansi_rgb[16][3] = {
    {  14,  14,  14 }, /* 0  Black (neutral) */
    { 212,  56,  56 }, /* 1  Red */
    {  52, 200,  80 }, /* 2  Green */
    { 220, 168,  44 }, /* 3  Yellow */
    {  56, 112, 224 }, /* 4  Blue */
    { 192,  72, 208 }, /* 5  Magenta */
    {  48, 192, 204 }, /* 6  Cyan */
    { 212, 212, 212 }, /* 7  White / Light Gray (neutral -> primary phosphor) */
    { 104, 104, 104 }, /* 8  Bright Black / Dark Gray (neutral) */
    { 255,  96,  96 }, /* 9  Bright Red */
    {  96, 248, 120 }, /* 10 Bright Green */
    { 255, 228,  96 }, /* 11 Bright Yellow */
    { 108, 168, 255 }, /* 12 Bright Blue */
    { 240, 124, 252 }, /* 13 Bright Magenta */
    { 104, 240, 252 }, /* 14 Bright Cyan */
    { 252, 252, 252 }, /* 15 Bright White (neutral -> bright primary phosphor) */
};

static vt_cell_t blank_cell(vterm_t *vt) {
    vt_cell_t c;
    c.cp = ' ';
    c.fg = vt->fg;
    c.bg = vt->bg;
    c.attrs = 0;
    return c;
}

static void clear_row(vterm_t *vt, int y, int x0, int x1) {
    if (y < 0 || y >= vt->rows) return;
    if (x0 < 0) x0 = 0;
    if (x1 > vt->cols) x1 = vt->cols;
    vt_cell_t b = blank_cell(vt);
    for (int x = x0; x < x1; x++) vt->cells[y][x] = b;
}

static void scrollback_push_row(vterm_t *vt, const vt_cell_t *row) {
    if (!vt->sb_cells) return;
    vt_cell_t *dst = &vt->sb_cells[(size_t)vt->sb_head * VTERM_MAX_COLS];
    memcpy(dst, row, (size_t)vt->cols * sizeof(vt_cell_t));
    if (vt->cols < VTERM_MAX_COLS) {
        vt_cell_t b = blank_cell(vt);
        for (int x = vt->cols; x < VTERM_MAX_COLS; x++) dst[x] = b;
    }
    vt->sb_head = (vt->sb_head + 1) % VTERM_SCROLLBACK_LINES;
    if (vt->sb_count < VTERM_SCROLLBACK_LINES) {
        vt->sb_count++;
    }
    vt->total_lines_scrolled++;
    if (vt->view_offset > 0) {
        vt->view_offset++;
        if (vt->view_offset > vt->sb_count) {
            vt->view_offset = vt->sb_count;
        }
    }
}

static void scroll_up(vterm_t *vt, int top, int bot, int n, bool save_history) {
    if (top < 0) top = 0;
    if (bot >= vt->rows) bot = vt->rows - 1;
    if (n <= 0 || top > bot) return;
    if (n > bot - top + 1) n = bot - top + 1;
    if (save_history && !vt->alt_screen && top == 0 && bot == vt->rows - 1) {
        for (int y = 0; y < n; y++) {
            scrollback_push_row(vt, vt->cells[y]);
        }
    }
    for (int y = top; y <= bot - n; y++) {
        memcpy(vt->cells[y], vt->cells[y + n], (size_t)vt->cols * sizeof(vt_cell_t));
    }
    for (int y = bot - n + 1; y <= bot; y++) {
        clear_row(vt, y, 0, vt->cols);
    }
}

static void scroll_down(vterm_t *vt, int top, int bot, int n) {
    if (top < 0) top = 0;
    if (bot >= vt->rows) bot = vt->rows - 1;
    if (n <= 0 || top > bot) return;
    if (n > bot - top + 1) n = bot - top + 1;
    for (int y = bot; y >= top + n; y--) {
        memcpy(vt->cells[y], vt->cells[y - n], (size_t)vt->cols * sizeof(vt_cell_t));
    }
    for (int y = top; y < top + n; y++) {
        clear_row(vt, y, 0, vt->cols);
    }
}

static uint32_t map_dec_gfx(uint32_t cp) {
    switch (cp) {
    case 'j': return 0x2518;
    case 'k': return 0x2510;
    case 'l': return 0x250C;
    case 'm': return 0x2514;
    case 'n': return 0x253C;
    case 'q': return 0x2500;
    case 't': return 0x251C;
    case 'u': return 0x2524;
    case 'v': return 0x2534;
    case 'w': return 0x252C;
    case 'x': return 0x2502;
    case 'a': return 0x2592;
    case 'f': return 0x00B0;
    case 'g': return 0x00B1;
    case '~': return 0x00B7;
    default:  return cp;
    }
}

static void put_codepoint(vterm_t *vt, uint32_t cp) {
    if (vt->g0_dec_gfx && cp >= 0x5F && cp <= 0x7E) {
        cp = map_dec_gfx(cp);
    }
    if (vt->pending_wrap) {
        vt->pending_wrap = false;
        vt->cur_x = 0;
        if (vt->cur_y == vt->scroll_bot) {
            scroll_up(vt, vt->scroll_top, vt->scroll_bot, 1, true);
        } else if (vt->cur_y < vt->rows - 1) {
            vt->cur_y++;
        }
    }
    if (vt->cur_y >= 0 && vt->cur_y < vt->rows && vt->cur_x >= 0 && vt->cur_x < vt->cols) {
        vt_cell_t *c = &vt->cells[vt->cur_y][vt->cur_x];
        c->cp = cp;
        c->fg = vt->fg;
        c->bg = vt->bg;
        c->attrs = vt->attrs;
    }
    if (vt->cur_x < vt->cols - 1) {
        vt->cur_x++;
    } else if (vt->autowrap) {
        vt->pending_wrap = true;
    }
}

static uint32_t xterm256_to_color(int idx) {
    if (idx < 0 || idx > 255) return VT_COLOR_DEFAULT;
    if (idx < 16) return VT_COLOR_ANSI(idx);
    if (idx >= 232) {
        int g = 8 + (idx - 232) * 10;
        if (g > 255) g = 255;
        return VT_COLOR_RGB(g, g, g);
    }
    static const uint8_t k_cube[6] = { 0, 95, 135, 175, 215, 255 };
    int c = idx - 16;
    int r = k_cube[(c / 36) % 6];
    int g = k_cube[(c / 6) % 6];
    int b = k_cube[c % 6];
    return VT_COLOR_RGB(r, g, b);
}

static uint8_t clamp_u8(int v) {
    if (v < 0) return 0;
    if (v > 255) return 255;
    return (uint8_t)v;
}

static void handle_sgr(vterm_t *vt) {
    int n = vt->csi_nparams;
    if (n == 0) {
        vt->fg = VT_COLOR_DEFAULT; vt->bg = VT_COLOR_DEFAULT; vt->attrs = 0;
        return;
    }
    for (int i = 0; i < n; i++) {
        int p = vt->csi_params[i];
        if (p == 0) {
            vt->fg = VT_COLOR_DEFAULT; vt->bg = VT_COLOR_DEFAULT; vt->attrs = 0;
        } else if (p == 1) {
            vt->attrs |= VT_ATTR_BOLD;
        } else if (p == 2) {
            vt->attrs |= VT_ATTR_DIM;
        } else if (p == 4) {
            vt->attrs |= VT_ATTR_UNDERLINE;
        } else if (p == 5) {
            vt->attrs |= VT_ATTR_BLINK;
        } else if (p == 7) {
            vt->attrs |= VT_ATTR_REVERSE;
        } else if (p == 22) {
            vt->attrs &= (uint8_t)~(VT_ATTR_BOLD | VT_ATTR_DIM);
        } else if (p == 24) {
            vt->attrs &= (uint8_t)~VT_ATTR_UNDERLINE;
        } else if (p == 25) {
            vt->attrs &= (uint8_t)~VT_ATTR_BLINK;
        } else if (p == 27) {
            vt->attrs &= (uint8_t)~VT_ATTR_REVERSE;
        } else if (p >= 30 && p <= 37) {
            vt->fg = VT_COLOR_ANSI(p - 30);
        } else if (p == 39) {
            vt->fg = VT_COLOR_DEFAULT;
        } else if (p >= 40 && p <= 47) {
            vt->bg = VT_COLOR_ANSI(p - 40);
        } else if (p == 49) {
            vt->bg = VT_COLOR_DEFAULT;
        } else if (p >= 90 && p <= 97) {
            vt->fg = VT_COLOR_ANSI(p - 90 + 8);
        } else if (p >= 100 && p <= 107) {
            vt->bg = VT_COLOR_ANSI(p - 100 + 8);
        } else if (p == 38 && i + 2 < n && vt->csi_params[i + 1] == 5) {
            vt->fg = xterm256_to_color(vt->csi_params[i + 2]);
            i += 2;
        } else if (p == 48 && i + 2 < n && vt->csi_params[i + 1] == 5) {
            vt->bg = xterm256_to_color(vt->csi_params[i + 2]);
            i += 2;
        } else if (p == 38 && i + 4 < n && vt->csi_params[i + 1] == 2) {
            vt->fg = VT_COLOR_RGB(clamp_u8(vt->csi_params[i + 2]),
                                  clamp_u8(vt->csi_params[i + 3]),
                                  clamp_u8(vt->csi_params[i + 4]));
            i += 4;
        } else if (p == 48 && i + 4 < n && vt->csi_params[i + 1] == 2) {
            vt->bg = VT_COLOR_RGB(clamp_u8(vt->csi_params[i + 2]),
                                  clamp_u8(vt->csi_params[i + 3]),
                                  clamp_u8(vt->csi_params[i + 4]));
            i += 4;
        }
    }
}

static int param_or(vterm_t *vt, int idx, int def) {
    if (idx >= vt->csi_nparams || vt->csi_params[idx] == 0) return def;
    return vt->csi_params[idx];
}

static void handle_csi(vterm_t *vt, uint8_t ch) {
    vt->pending_wrap = false;
    if (vt->csi_priv) {
        int p = (vt->csi_nparams > 0) ? vt->csi_params[0] : 0;
        if (ch == 'h' || ch == 'l') {
            bool set = (ch == 'h');
            if (p == 25) vt->cursor_visible = set;
            else if (p == 1) vt->app_cursor_keys = set;
            else if (p == 7) vt->autowrap = set;
            else if (p == 1049 || p == 47) {
                if (set && !vt->alt_screen) {
                    memcpy(vt->alt_cells, vt->cells, sizeof(vt->cells));
                    vt->alt_screen = true;
                    vt->view_offset = 0;
                    for (int y = 0; y < vt->rows; y++) clear_row(vt, y, 0, vt->cols);
                    vt->cur_x = 0; vt->cur_y = 0;
                } else if (!set && vt->alt_screen) {
                    memcpy(vt->cells, vt->alt_cells, sizeof(vt->cells));
                    vt->alt_screen = false;
                }
            }
        }
        return;
    }

    switch (ch) {
    case 'A': {
        int n = param_or(vt, 0, 1);
        vt->cur_y -= n;
        if (vt->cur_y < vt->scroll_top) vt->cur_y = vt->scroll_top;
        break;
    }
    case 'B': {
        int n = param_or(vt, 0, 1);
        vt->cur_y += n;
        if (vt->cur_y > vt->scroll_bot) vt->cur_y = vt->scroll_bot;
        break;
    }
    case 'C': {
        int n = param_or(vt, 0, 1);
        vt->cur_x += n;
        if (vt->cur_x >= vt->cols) vt->cur_x = vt->cols - 1;
        break;
    }
    case 'D': {
        int n = param_or(vt, 0, 1);
        vt->cur_x -= n;
        if (vt->cur_x < 0) vt->cur_x = 0;
        break;
    }
    case 'E': {
        int n = param_or(vt, 0, 1);
        vt->cur_x = 0;
        vt->cur_y += n;
        if (vt->cur_y >= vt->rows) vt->cur_y = vt->rows - 1;
        break;
    }
    case 'F': {
        int n = param_or(vt, 0, 1);
        vt->cur_x = 0;
        vt->cur_y -= n;
        if (vt->cur_y < 0) vt->cur_y = 0;
        break;
    }
    case 'G': {
        int c = param_or(vt, 0, 1) - 1;
        if (c < 0) c = 0;
        if (c >= vt->cols) c = vt->cols - 1;
        vt->cur_x = c;
        break;
    }
    case 'd': {
        int r = param_or(vt, 0, 1) - 1;
        if (r < 0) r = 0;
        if (r >= vt->rows) r = vt->rows - 1;
        vt->cur_y = r;
        break;
    }
    case 'H':
    case 'f': {
        int r = param_or(vt, 0, 1) - 1;
        int c = param_or(vt, 1, 1) - 1;
        if (r < 0) r = 0;
        if (r >= vt->rows) r = vt->rows - 1;
        if (c < 0) c = 0;
        if (c >= vt->cols) c = vt->cols - 1;
        vt->cur_y = r;
        vt->cur_x = c;
        break;
    }
    case 'J': {
        int mode = (vt->csi_nparams > 0) ? vt->csi_params[0] : 0;
        if (mode == 0) {
            clear_row(vt, vt->cur_y, vt->cur_x, vt->cols);
            for (int y = vt->cur_y + 1; y < vt->rows; y++) clear_row(vt, y, 0, vt->cols);
        } else if (mode == 1) {
            for (int y = 0; y < vt->cur_y; y++) clear_row(vt, y, 0, vt->cols);
            clear_row(vt, vt->cur_y, 0, vt->cur_x + 1);
        } else if (mode == 2 || mode == 3) {
            for (int y = 0; y < vt->rows; y++) clear_row(vt, y, 0, vt->cols);
            if (mode == 3) {
                vt->sb_head = 0;
                vt->sb_count = 0;
                vt->view_offset = 0;
            }
        }
        break;
    }
    case 'K': {
        int mode = (vt->csi_nparams > 0) ? vt->csi_params[0] : 0;
        if (mode == 0) clear_row(vt, vt->cur_y, vt->cur_x, vt->cols);
        else if (mode == 1) clear_row(vt, vt->cur_y, 0, vt->cur_x + 1);
        else if (mode == 2) clear_row(vt, vt->cur_y, 0, vt->cols);
        break;
    }
    case 'L':
        scroll_down(vt, vt->cur_y, vt->scroll_bot, param_or(vt, 0, 1));
        break;
    case 'M':
        scroll_up(vt, vt->cur_y, vt->scroll_bot, param_or(vt, 0, 1), false);
        break;
    case 'S':
        scroll_up(vt, vt->scroll_top, vt->scroll_bot, param_or(vt, 0, 1), true);
        break;
    case 'T':
        scroll_down(vt, vt->scroll_top, vt->scroll_bot, param_or(vt, 0, 1));
        break;
    case 'P': {
        int n = param_or(vt, 0, 1);
        if (n > vt->cols - vt->cur_x) n = vt->cols - vt->cur_x;
        for (int x = vt->cur_x; x < vt->cols - n; x++) {
            vt->cells[vt->cur_y][x] = vt->cells[vt->cur_y][x + n];
        }
        clear_row(vt, vt->cur_y, vt->cols - n, vt->cols);
        break;
    }
    case '@': {
        int n = param_or(vt, 0, 1);
        if (n > vt->cols - vt->cur_x) n = vt->cols - vt->cur_x;
        for (int x = vt->cols - 1; x >= vt->cur_x + n; x--) {
            vt->cells[vt->cur_y][x] = vt->cells[vt->cur_y][x - n];
        }
        clear_row(vt, vt->cur_y, vt->cur_x, vt->cur_x + n);
        break;
    }
    case 'X': {
        int n = param_or(vt, 0, 1);
        clear_row(vt, vt->cur_y, vt->cur_x, vt->cur_x + n);
        break;
    }
    case 'r': {
        int top = param_or(vt, 0, 1) - 1;
        int bot = param_or(vt, 1, vt->rows) - 1;
        if (top < 0) top = 0;
        if (bot >= vt->rows) bot = vt->rows - 1;
        if (top < bot) {
            vt->scroll_top = top;
            vt->scroll_bot = bot;
            vt->cur_x = 0;
            vt->cur_y = 0;
        }
        break;
    }
    case 'm':
        handle_sgr(vt);
        break;
    case 's':
        vt->saved_x = vt->cur_x; vt->saved_y = vt->cur_y;
        vt->saved_fg = vt->fg; vt->saved_bg = vt->bg; vt->saved_attrs = vt->attrs;
        break;
    case 'u':
        vt->cur_x = vt->saved_x; vt->cur_y = vt->saved_y;
        vt->fg = vt->saved_fg; vt->bg = vt->saved_bg; vt->attrs = vt->saved_attrs;
        break;
    case 'n': {
        int p = (vt->csi_nparams > 0) ? vt->csi_params[0] : 0;
        if (vt->reply_fn) {
            char reply[32];
            if (p == 6) {
                int len = snprintf(reply, sizeof(reply), "\x1b[%d;%dR", vt->cur_y + 1, vt->cur_x + 1);
                vt->reply_fn(vt->reply_ud, (const uint8_t *)reply, (size_t)len);
            } else if (p == 5) {
                vt->reply_fn(vt->reply_ud, (const uint8_t *)"\x1b[0n", 4);
            }
        }
        break;
    }
    case 'c':
        if (vt->reply_fn) {
            vt->reply_fn(vt->reply_ud, (const uint8_t *)"\x1b[?1;2c", 7);
        }
        break;
    default:
        break;
    }
}

static void feed_byte(vterm_t *vt, uint8_t b) {
    if (vt->state == ST_OSC) {
        if (b == 0x07 || b == 0x9C) vt->state = ST_NORMAL;
        else if (b == 0x1B) vt->state = ST_ESC;
        return;
    }
    if (vt->state == ST_ESC_CHARSET) {
        vt->g0_dec_gfx = (b == '0');
        vt->state = ST_NORMAL;
        return;
    }
    if (vt->state == ST_ESC) {
        if (b == '[') {
            vt->state = ST_CSI;
            vt->csi_nparams = 0;
            vt->csi_params[0] = 0;
            vt->csi_priv = false;
        } else if (b == ']') {
            vt->state = ST_OSC;
        } else if (b == '(' || b == ')') {
            vt->state = ST_ESC_CHARSET;
        } else {
            vt->state = ST_NORMAL;
            if (b == '7') {
                vt->saved_x = vt->cur_x; vt->saved_y = vt->cur_y;
                vt->saved_fg = vt->fg; vt->saved_bg = vt->bg; vt->saved_attrs = vt->attrs;
            } else if (b == '8') {
                vt->cur_x = vt->saved_x; vt->cur_y = vt->saved_y;
                vt->fg = vt->saved_fg; vt->bg = vt->saved_bg; vt->attrs = vt->saved_attrs;
            } else if (b == 'D') {
                if (vt->cur_y == vt->scroll_bot) scroll_up(vt, vt->scroll_top, vt->scroll_bot, 1, true);
                else if (vt->cur_y < vt->rows - 1) vt->cur_y++;
            } else if (b == 'M') {
                if (vt->cur_y == vt->scroll_top) scroll_down(vt, vt->scroll_top, vt->scroll_bot, 1);
                else if (vt->cur_y > 0) vt->cur_y--;
            } else if (b == 'E') {
                vt->cur_x = 0;
                if (vt->cur_y == vt->scroll_bot) scroll_up(vt, vt->scroll_top, vt->scroll_bot, 1, true);
                else if (vt->cur_y < vt->rows - 1) vt->cur_y++;
            } else if (b == 'c') {
                vterm_reset(vt);
            }
        }
        return;
    }
    if (vt->state == ST_CSI) {
        if (b == '?' || b == '>') {
            vt->csi_priv = true;
            return;
        }
        if (b >= '0' && b <= '9') {
            if (vt->csi_nparams == 0) { vt->csi_nparams = 1; vt->csi_params[0] = 0; }
            int idx = vt->csi_nparams - 1;
            if (idx < 16) vt->csi_params[idx] = vt->csi_params[idx] * 10 + (b - '0');
            return;
        }
        if (b == ';') {
            if (vt->csi_nparams == 0) { vt->csi_nparams = 1; vt->csi_params[0] = 0; }
            if (vt->csi_nparams < 16) vt->csi_params[vt->csi_nparams++] = 0;
            return;
        }
        if (b >= 0x40 && b <= 0x7E) {
            handle_csi(vt, b);
            vt->state = ST_NORMAL;
        } else if (b == 0x1B) {
            vt->state = ST_ESC;
        }
        return;
    }

    /* Normal state */
    if (vt->utf8_rem > 0) {
        if ((b & 0xC0) == 0x80) {
            vt->utf8_cp = (vt->utf8_cp << 6) | (b & 0x3F);
            if (--vt->utf8_rem == 0) put_codepoint(vt, vt->utf8_cp);
            return;
        } else {
            vt->utf8_rem = 0;
        }
    }

    if (b == 0x1B) {
        vt->state = ST_ESC;
        return;
    }
    if (b == '\r') {
        vt->cur_x = 0;
        vt->pending_wrap = false;
        return;
    }
    if (b == '\n' || b == '\v' || b == '\f') {
        vt->pending_wrap = false;
        if (vt->cur_y == vt->scroll_bot) {
            scroll_up(vt, vt->scroll_top, vt->scroll_bot, 1, true);
        } else if (vt->cur_y < vt->rows - 1) {
            vt->cur_y++;
        }
        return;
    }
    if (b == '\b') {
        vt->pending_wrap = false;
        if (vt->cur_x > 0) vt->cur_x--;
        return;
    }
    if (b == '\t') {
        vt->pending_wrap = false;
        int next = (vt->cur_x + 8) & ~7;
        if (next >= vt->cols) next = vt->cols - 1;
        vt->cur_x = next;
        return;
    }
    if (b == '\a') {
        vt->bell_ticks = 8;
        return;
    }
    if (b < 0x20 || b == 0x7F) {
        return;
    }
    if (b < 0x80) {
        put_codepoint(vt, b);
    } else if ((b & 0xE0) == 0xC0) {
        vt->utf8_cp = b & 0x1F; vt->utf8_rem = 1;
    } else if ((b & 0xF0) == 0xE0) {
        vt->utf8_cp = b & 0x0F; vt->utf8_rem = 2;
    } else if ((b & 0xF8) == 0xF0) {
        vt->utf8_cp = b & 0x07; vt->utf8_rem = 3;
    }
}

void vterm_reset(vterm_t *vt) {
    vt->fg = VT_COLOR_DEFAULT; vt->bg = VT_COLOR_DEFAULT; vt->attrs = 0;
    vt->saved_fg = VT_COLOR_DEFAULT; vt->saved_bg = VT_COLOR_DEFAULT; vt->saved_attrs = 0;
    vt->cur_x = 0; vt->cur_y = 0;
    vt->saved_x = 0; vt->saved_y = 0;
    vt->scroll_top = 0; vt->scroll_bot = vt->rows - 1;
    vt->cursor_visible = true;
    vt->autowrap = true;
    vt->app_cursor_keys = false;
    vt->pending_wrap = false;
    vt->g0_dec_gfx = false;
    vt->alt_screen = false;
    vt->sb_head = 0;
    vt->sb_count = 0;
    vt->view_offset = 0;
    vt->total_lines_scrolled = 0;
    vt->state = ST_NORMAL;
    vt->utf8_rem = 0;
    for (int y = 0; y < vt->rows; y++) clear_row(vt, y, 0, vt->cols);
    vt->dirty = true;
}

void vterm_init(vterm_t *vt, int cols, int rows, vterm_reply_fn reply_fn, void *reply_ud) {
    memset(vt, 0, sizeof(*vt));
    if (cols < 40) cols = 40;
    if (cols > VTERM_MAX_COLS) cols = VTERM_MAX_COLS;
    if (rows < 12) rows = 12;
    if (rows > VTERM_MAX_ROWS) rows = VTERM_MAX_ROWS;
    vt->cols = cols;
    vt->rows = rows;
    vt->reply_fn = reply_fn;
    vt->reply_ud = reply_ud;
    vt->sb_cells = calloc((size_t)VTERM_SCROLLBACK_LINES * VTERM_MAX_COLS, sizeof(vt_cell_t));
    pthread_mutex_init(&vt->lock, NULL);
    vterm_reset(vt);
}

void vterm_destroy(vterm_t *vt) {
    pthread_mutex_destroy(&vt->lock);
    free(vt->sb_cells);
    vt->sb_cells = NULL;
}

void vterm_scroll_view(vterm_t *vt, int delta_lines) {
    if (!delta_lines) return;
    pthread_mutex_lock(&vt->lock);
    if (!vt->alt_screen) {
        int next = vt->view_offset + delta_lines;
        if (next < 0) next = 0;
        if (next > vt->sb_count) next = vt->sb_count;
        if (next != vt->view_offset) {
            vt->view_offset = next;
            vt->dirty = true;
        }
    }
    pthread_mutex_unlock(&vt->lock);
}

void vterm_scroll_to_bottom(vterm_t *vt) {
    pthread_mutex_lock(&vt->lock);
    if (vt->view_offset != 0) {
        vt->view_offset = 0;
        vt->dirty = true;
    }
    pthread_mutex_unlock(&vt->lock);
}

int vterm_get_view_offset(vterm_t *vt, int *out_total) {
    pthread_mutex_lock(&vt->lock);
    int off = vt->alt_screen ? 0 : vt->view_offset;
    if (out_total) *out_total = vt->sb_count;
    pthread_mutex_unlock(&vt->lock);
    return off;
}

void vterm_get_paper_state(vterm_t *vt, double *out_paper_line, float *out_head_col, bool *out_at_live) {
    pthread_mutex_lock(&vt->lock);
    int off = vt->alt_screen ? 0 : vt->view_offset;
    int base_row = (vt->sb_count == 0) ? vt->cur_y : (vt->rows - 1);
    if (out_paper_line) *out_paper_line = (double)vt->total_lines_scrolled + (double)base_row - (double)off;
    if (out_head_col)   *out_head_col   = (vt->cols > 0) ? ((float)vt->cur_x + 0.5f) / (float)vt->cols : 0.0f;
    if (out_at_live)    *out_at_live    = (off == 0);
    pthread_mutex_unlock(&vt->lock);
}

void vterm_feed(vterm_t *vt, const uint8_t *data, size_t len) {
    if (!len) return;
    pthread_mutex_lock(&vt->lock);
    for (size_t i = 0; i < len; i++) {
        feed_byte(vt, data[i]);
    }
    vt->dirty = true;
    pthread_mutex_unlock(&vt->lock);
}

static void resolve_color(uint32_t col, bool is_fg, bool bold, uint8_t *r, uint8_t *g, uint8_t *b) {
    uint32_t kind = col & VT_COLOR_KIND_MASK;
    if (kind == VT_COLOR_KIND_RGB) {
        *r = (uint8_t)((col >> 16) & 0xFFu);
        *g = (uint8_t)((col >> 8)  & 0xFFu);
        *b = (uint8_t)(col & 0xFFu);
    } else if (kind == VT_COLOR_KIND_ANSI) {
        uint8_t idx = (uint8_t)(col & 0x0Fu);
        if (is_fg && bold && idx < 8) idx += 8;
        *r = k_ansi_rgb[idx][0];
        *g = k_ansi_rgb[idx][1];
        *b = k_ansi_rgb[idx][2];
    } else {
        /* VT_COLOR_DEFAULT: pure neutral monochrome luminance (zero chroma) */
        uint8_t v = is_fg ? (bold ? 252 : 214) : 0;
        *r = v; *g = v; *b = v;
    }
}

void vterm_render_rgba(vterm_t *vt, uint8_t *rgba_out, bool blink_on, font_style_t font_style) {
    pthread_mutex_lock(&vt->lock);
    const int tex_w = vt->cols * 16;
    const int tex_h = vt->rows * 32;
    uint8_t cov[32][16];

    int off = vt->alt_screen ? 0 : vt->view_offset;
    if (off > vt->sb_count) off = vt->sb_count;
    if (off < 0) off = 0;

    bool is_paper = (font_style == FONT_STYLE_LA30);
    int bottom_shift = (is_paper && !vt->alt_screen && off == 0 && vt->sb_count == 0)
                           ? ((vt->rows - 1) - vt->cur_y)
                           : 0;
    vt_cell_t blank = blank_cell(vt);

    for (int y = 0; y < vt->rows; y++) {
        int vline = y - off - bottom_shift;
        const vt_cell_t *src_row = NULL;
        if (vline >= 0 && vline < vt->rows) {
            src_row = vt->cells[vline];
        } else if (vline < 0 && bottom_shift == 0 && vt->sb_cells) {
            int sb_idx = ((vt->sb_head + vline) % VTERM_SCROLLBACK_LINES + VTERM_SCROLLBACK_LINES) % VTERM_SCROLLBACK_LINES;
            src_row = &vt->sb_cells[(size_t)sb_idx * VTERM_MAX_COLS];
        }

        for (int x = 0; x < vt->cols; x++) {
            vt_cell_t c = src_row ? src_row[x] : blank;
            bool bold = (c.attrs & VT_ATTR_BOLD) != 0;
            uint8_t fr, fg, fb, br, bg, bb;
            resolve_color(c.fg, true,  bold,  &fr, &fg, &fb);
            resolve_color(c.bg, false, false, &br, &bg, &bb);

            bool rev = (c.attrs & VT_ATTR_REVERSE) != 0;
            bool is_cur = !is_paper && (off == 0) && vt->cursor_visible && blink_on && (x == vt->cur_x && y == vt->cur_y);
            bool is_amiga_cur = (is_cur && font_style == FONT_STYLE_AMIGA);
            if (is_amiga_cur) {
                /* Classic Amiga Workbench 1.3 solid orange (#FF8800) block cursor */
                br = 255; bg = 136; bb = 0;
                fr = 0;   fg = 0;   fb = 0;
            } else {
                if (is_cur) rev = !rev;
                if (rev) {
                    uint8_t tr = fr, tg = fg, tb = fb;
                    fr = br; fg = bg; fb = bb;
                    br = tr; bg = tg; bb = tb;
                }
            }

            if (c.attrs & VT_ATTR_DIM) {
                fr = (uint8_t)(fr * 2 / 3);
                fg = (uint8_t)(fg * 2 / 3);
                fb = (uint8_t)(fb * 2 / 3);
            }
            if ((c.attrs & VT_ATTR_BLINK) && !blink_on) {
                fr = br; fg = bg; fb = bb;
            }

            font16x32_render_cell(c.cp, font_style, (c.attrs & VT_ATTR_UNDERLINE) != 0, cov);
            uint8_t px_alpha = is_amiga_cur ? 0 : 255;

            for (int row = 0; row < 32; row++) {
                uint8_t *dst = rgba_out + (((y * 32 + row) * tex_w) + x * 16) * 4;
                for (int col = 0; col < 16; col++) {
                    uint8_t a = cov[row][col];
                    if (a == 255) {
                        dst[0] = fr; dst[1] = fg; dst[2] = fb;
                    } else if (a == 0) {
                        dst[0] = br; dst[1] = bg; dst[2] = bb;
                    } else {
                        uint32_t inv = 255u - a;
                        dst[0] = (uint8_t)((fr * a + br * inv) / 255u);
                        dst[1] = (uint8_t)((fg * a + bg * inv) / 255u);
                        dst[2] = (uint8_t)((fb * a + bb * inv) / 255u);
                    }
                    dst[3] = px_alpha;
                    dst += 4;
                }
            }
        }
    }

    /* Subtle right-edge scrollbar indicator while viewing scrollback history */
    if (off > 0 && vt->sb_count > 0 && tex_w >= 4) {
        int total_lines = vt->sb_count + vt->rows;
        int thumb_h = (tex_h * vt->rows) / total_lines;
        if (thumb_h < 24) thumb_h = 24;
        if (thumb_h > tex_h) thumb_h = tex_h;
        int max_y = tex_h - thumb_h;
        int thumb_y = (int)((int64_t)max_y * (vt->sb_count - off) / vt->sb_count);
        for (int py = 0; py < tex_h; py++) {
            bool in_thumb = (py >= thumb_y && py < thumb_y + thumb_h);
            uint8_t r = in_thumb ? 224 : 58;
            uint8_t g = in_thumb ? 224 : 58;
            uint8_t b = in_thumb ? 224 : 58;
            uint8_t *dst = rgba_out + ((size_t)py * tex_w + (tex_w - 4)) * 4;
            for (int px = 0; px < 4; px++) {
                dst[0] = r; dst[1] = g; dst[2] = b; dst[3] = 255;
                dst += 4;
            }
        }
    }

    if (vt->bell_ticks > 0) vt->bell_ticks--;
    vt->dirty = false;
    pthread_mutex_unlock(&vt->lock);
}
