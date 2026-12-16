#ifndef CRT_GL_H
#define CRT_GL_H

#include <SDL2/SDL.h>
#include <GL/glew.h>
#include <stdbool.h>
#include <stdint.h>
#include "font8x16.h"

typedef enum {
    CRT_TERM_VT430  = 0, /* Retro-futuristic VT-430 Neonlights (Neon Violet + KITT scanner & LEDs) */
    CRT_TERM_VT100  = 1, /* 1978 DEC VT100 (P4 cool blue-white, curved hood) */
    CRT_TERM_VT220  = 2, /* 1983 DEC VT220 (P31 green, compact chamfered DEC) */
    CRT_TERM_VT240  = 3, /* 1983 DEC VT240 (P3 amber/orange, ReGIS VT200) */
    CRT_TERM_VT52   = 4, /* 1975 DEC VT52  (P4 white, 7x7 dot-matrix) */
    CRT_TERM_VT05   = 5, /* 1970 DEC VT05  (P4 pale cyan-white, 5x7 dot-matrix) */
    CRT_TERM_LA30   = 6, /* 1970 DEC LA30  (DECwriter continuous greenbar paper, 5x7) */
    CRT_TERM_VTREK  = 7, /* 24th-century Starfleet LCARS subspace console */
    CRT_TERM_AMIGA  = 8, /* 1987 Commodore 1084S + Amiga Workbench 1.3 (AmigaShell, Topaz 8) */
    CRT_TERM_COUNT
} crt_term_t;

typedef struct {
    bool power_on;
    bool online;
    bool uart_act;
    bool turbo;
    bool caps_lock;
    bool sd_act[4];
    bool p1_red;
    bool p1_green;
} crt_leds_t;

typedef struct {
    SDL_Window   *win;
    SDL_GLContext gl_ctx;
    int win_w, win_h;
    int tex_w, tex_h;

    GLuint vao;
    GLuint term_tex;
    GLuint burn_fbo[2];
    GLuint burn_tex[2];
    GLuint label_tex[CRT_TERM_COUNT];
    GLuint bezel_png_tex[CRT_TERM_COUNT];
    GLuint amiga_chrome_tex;
    float  bezel_aspect[CRT_TERM_COUNT];
    int    burn_idx;

    GLuint prog_burn;
    GLuint prog_crt;
    GLuint prog_paper;
    GLuint prog_bezel;
    GLuint prog_overlay;
    GLuint prog_leds;

    crt_term_t term;
    bool       color_override; /* Optional 16-color ANSI mode (Ctrl+Shift+0) */
    bool       bezel_enabled;  /* Toggle bezel on/off (Ctrl+Shift+B) */
    bool       crt_enabled;    /* Toggle CRT curvature/scanlines/bloom (Ctrl+Shift+C) */
    bool       fullscreen;
    bool       zoom_target;    /* Toggle animated zoom into 4:3 CRT tube (Shift+F11) */
    float      zoom_t;         /* Animated zoom progress 0.0 (normal) .. 1.0 (4:3 CRT) */
    bool       auto_zoom;      /* Auto zoom-in on typing, zoom-out after idle timeout (-a/--auto) */
    float      auto_zoom_timeout; /* Idle seconds before auto zoom-out (default 3.0f) */
    float      auto_zoom_idle;    /* Elapsed idle seconds since last user input */
    float      time_sec;

    /* LA30 continuous paper & print-head carriage state */
    float      paper_line;
    float      head_col;
    float      head_col_smooth;
    bool       head_visible;
    int        term_rows;
} crt_gl_t;

bool         crt_gl_init(crt_gl_t *crt, int tex_w, int tex_h, crt_term_t term);
void         crt_gl_destroy(crt_gl_t *crt);
void         crt_gl_resize(crt_gl_t *crt, int win_w, int win_h);
void         crt_gl_toggle_fullscreen(crt_gl_t *crt);
void         crt_gl_toggle_zoom(crt_gl_t *crt);
void         crt_gl_notify_activity(crt_gl_t *crt);
void         crt_gl_upload_frame(crt_gl_t *crt, const uint8_t *rgba);
void         crt_gl_render(crt_gl_t *crt, float dt, const crt_leds_t *leds);

const char  *crt_term_name(crt_term_t t);
font_style_t crt_term_font_style(crt_term_t t);
bool         crt_parse_term(const char *s, crt_term_t *out);

#endif
