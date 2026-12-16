#define _DEFAULT_SOURCE
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <time.h>
#include <termios.h>
#include <fcntl.h>
#include <poll.h>
#include <pty.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <signal.h>
#include <pthread.h>

#include "vterm.h"
#include "crt_gl.h"

#define RETROGLASS_VERSION "1.0.0"

typedef struct {
    vterm_t       vt;
    volatile bool running;
    bool          headless;

    /* Backend: local PTY login shell (default) or real serial port (-D <dev> -b <baud>) */
    const char   *serial_dev;
    int           serial_baud;
    int           io_fd;
    bool          shell_mode;
    pid_t         shell_pid;
    volatile bool online;
    volatile uint32_t rx_ticks;
    volatile uint32_t tx_ticks;
} rg_app_t;

static volatile sig_atomic_t g_sigint = 0;
static void on_sigint(int sig) { (void)sig; g_sigint = 1; }

static bool baud_to_speed(int baud, speed_t *out) {
    switch (baud) {
    case 300:    *out = B300;    return true;
    case 1200:   *out = B1200;   return true;
    case 2400:   *out = B2400;   return true;
    case 4800:   *out = B4800;   return true;
    case 9600:   *out = B9600;   return true;
    case 19200:  *out = B19200;  return true;
    case 38400:  *out = B38400;  return true;
    case 57600:  *out = B57600;  return true;
    case 115200: *out = B115200; return true;
#ifdef B230400
    case 230400: *out = B230400; return true;
#endif
#ifdef B460800
    case 460800: *out = B460800; return true;
#endif
#ifdef B921600
    case 921600: *out = B921600; return true;
#endif
    default: return false;
    }
}

static int open_serial_port(const char *dev, int baud) {
    speed_t spd;
    if (!baud_to_speed(baud, &spd)) {
        fprintf(stderr, "Error: unsupported baud rate %d (supported: 300..921600)\n", baud);
        return -1;
    }
    int fd = open(dev, O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (fd < 0) {
        fprintf(stderr, "Error: failed to open serial device '%s': %s\n", dev, strerror(errno));
        return -1;
    }
    int fl = fcntl(fd, F_GETFL, 0);
    if (fl >= 0) fcntl(fd, F_SETFL, fl & ~O_NONBLOCK);

    struct termios tio;
    if (tcgetattr(fd, &tio) == 0) {
        cfmakeraw(&tio);
        tio.c_cflag |= (tcflag_t)(CLOCAL | CREAD | CS8);
        tio.c_cflag &= (tcflag_t)~(PARENB | CSTOPB);
#ifdef CRTSCTS
        tio.c_cflag &= (tcflag_t)~CRTSCTS;
#endif
        tio.c_cc[VMIN]  = 0;
        tio.c_cc[VTIME] = 1;
        cfsetispeed(&tio, spd);
        cfsetospeed(&tio, spd);
        tcsetattr(fd, TCSANOW, &tio);
    }
    /* Assert DTR/RTS for USB-CDC boards (e.g. /dev/ttyACM*) */
    int mflags = TIOCM_DTR | TIOCM_RTS;
    (void)ioctl(fd, TIOCMBIS, &mflags);
    tcflush(fd, TCIOFLUSH);
    return fd;
}

static int spawn_login_shell(int cols, int rows, pid_t *out_pid) {
    struct winsize ws;
    memset(&ws, 0, sizeof(ws));
    ws.ws_col = (unsigned short)cols;
    ws.ws_row = (unsigned short)rows;

    int master_fd = -1;
    pid_t pid = forkpty(&master_fd, NULL, NULL, &ws);
    if (pid < 0) {
        fprintf(stderr, "Error: forkpty failed: %s\n", strerror(errno));
        return -1;
    }
    if (pid == 0) {
        setenv("TERM", "xterm-256color", 1);
        const char *sh = getenv("SHELL");
        if (!sh || !sh[0]) sh = "/bin/bash";
        const char *base = strrchr(sh, '/');
        base = base ? (base + 1) : sh;
        char argv0[128];
        snprintf(argv0, sizeof(argv0), "-%s", base);
        execl(sh, argv0, (char *)NULL);
        execl("/bin/sh", "-sh", (char *)NULL);
        _exit(127);
    }
    if (out_pid) *out_pid = pid;
    return master_fd;
}

static void app_send_bytes(rg_app_t *app, const uint8_t *data, size_t len) {
    if (!len || app->io_fd < 0) return;
    size_t off = 0;
    while (off < len) {
        ssize_t w = write(app->io_fd, data + off, len - off);
        if (w > 0) {
            off += (size_t)w;
        } else if (w < 0 && errno == EINTR) {
            continue;
        } else {
            break;
        }
    }
    app->tx_ticks = 6;
}

static void vterm_reply_cb(void *ud, const uint8_t *data, size_t len) {
    app_send_bytes((rg_app_t *)ud, data, len);
}

static void *io_thread_fn(void *arg) {
    rg_app_t *app = (rg_app_t *)arg;
    uint8_t buf[512];
    app->online = true;
    while (app->running) {
        struct pollfd pfd = { .fd = app->io_fd, .events = POLLIN, .revents = 0 };
        int rc = poll(&pfd, 1, 20);
        if (rc > 0 && (pfd.revents & POLLIN)) {
            ssize_t n = read(app->io_fd, buf, sizeof(buf));
            if (n > 0) {
                app->rx_ticks = 6;
                if (app->headless) {
                    ssize_t wr = write(STDOUT_FILENO, buf, (size_t)n);
                    (void)wr;
                } else {
                    vterm_feed(&app->vt, buf, (size_t)n);
                }
            } else if (n == 0 || (n < 0 && errno == EIO)) {
                app->online = false;
                if (app->shell_mode) {
                    app->running = false;
                    break;
                }
            }
        } else if (rc > 0 && (pfd.revents & (POLLHUP | POLLERR | POLLNVAL))) {
            app->online = false;
            if (app->shell_mode) {
                app->running = false;
                break;
            }
            struct timespec ts = { 0, 50000000L };
            nanosleep(&ts, NULL);
        }
    }
    return NULL;
}

static void update_window_title(rg_app_t *app, crt_gl_t *crt, int scroll_off) {
    char mode[96];
    if (app->shell_mode) {
        snprintf(mode, sizeof(mode), "SHELL");
    } else {
        snprintf(mode, sizeof(mode), "%s @ %d", app->serial_dev, app->serial_baud);
    }
    char title[256];
    if (scroll_off > 0) {
        snprintf(title, sizeof(title),
                 "RetroGlass  [%s%s | %s%s | SCROLL -%d]",
                 crt_term_name(crt->term),
                 crt->color_override ? " + Color" : "",
                 mode,
                 crt->auto_zoom ? " | AUTO" : "",
                 scroll_off);
    } else {
        snprintf(title, sizeof(title),
                 "RetroGlass  [%s%s | %s%s]",
                 crt_term_name(crt->term),
                 crt->color_override ? " + Color" : "",
                 mode,
                 crt->auto_zoom ? " | AUTO" : "");
    }
    SDL_SetWindowTitle(crt->win, title);
}

static void send_str(rg_app_t *app, const char *s) {
    vterm_scroll_to_bottom(&app->vt);
    app_send_bytes(app, (const uint8_t *)s, strlen(s));
}

static void handle_keydown(rg_app_t *app, crt_gl_t *crt, const SDL_KeyboardEvent *ev) {
    SDL_Keycode sym = ev->keysym.sym;
    uint16_t mod = ev->keysym.mod;
    bool ctrl  = (mod & KMOD_CTRL) != 0;
    bool shift = (mod & KMOD_SHIFT) != 0;
    bool alt   = (mod & KMOD_LALT) != 0; /* Keep Right-Alt (AltGr) free for SDL_TEXTINPUT */

    /* GUI hotkeys */
    if (sym == SDLK_F11 && shift) {
        crt_gl_toggle_zoom(crt);
        return;
    }
    if (sym == SDLK_F11 || (alt && (sym == SDLK_RETURN || sym == SDLK_KP_ENTER))) {
        crt_gl_toggle_fullscreen(crt);
        return;
    }
    if (ctrl && shift) {
        int off = vterm_get_view_offset(&app->vt, NULL);
        if (sym == SDLK_1) { crt->term = CRT_TERM_VT430; update_window_title(app, crt, off); return; }
        if (sym == SDLK_2) { crt->term = CRT_TERM_VT100; update_window_title(app, crt, off); return; }
        if (sym == SDLK_3) { crt->term = CRT_TERM_VT220; update_window_title(app, crt, off); return; }
        if (sym == SDLK_4) { crt->term = CRT_TERM_VT240; update_window_title(app, crt, off); return; }
        if (sym == SDLK_5) { crt->term = CRT_TERM_VT52;  update_window_title(app, crt, off); return; }
        if (sym == SDLK_6) { crt->term = CRT_TERM_VT05;  update_window_title(app, crt, off); return; }
        if (sym == SDLK_7) { crt->term = CRT_TERM_LA30;  update_window_title(app, crt, off); return; }
        if (sym == SDLK_8) { crt->term = CRT_TERM_VTREK; update_window_title(app, crt, off); return; }
        if (sym == SDLK_9) { crt->term = CRT_TERM_AMIGA; update_window_title(app, crt, off); return; }
        if (sym == SDLK_0) { crt->color_override = !crt->color_override; update_window_title(app, crt, off); return; }
        if (sym == SDLK_a) { crt->auto_zoom = !crt->auto_zoom; crt->auto_zoom_idle = 0.0f; update_window_title(app, crt, off); return; }
        if (sym == SDLK_b) { crt->bezel_enabled = !crt->bezel_enabled; return; }
        if (sym == SDLK_c) { crt->crt_enabled = !crt->crt_enabled; return; }
        if (sym == SDLK_r) {
            vterm_scroll_to_bottom(&app->vt);
            vterm_reset(&app->vt);
            if (!app->shell_mode && app->io_fd >= 0) {
                tcsendbreak(app->io_fd, 0);
            }
            return;
        }
    }

    /* Scrollback navigation hotkeys */
    if (shift && !ctrl && !alt) {
        int half = app->vt.rows / 2;
        if (half < 1) half = 1;
        if (sym == SDLK_PAGEUP)   { crt_gl_notify_activity(crt); vterm_scroll_view(&app->vt, half); return; }
        if (sym == SDLK_PAGEDOWN) { crt_gl_notify_activity(crt); vterm_scroll_view(&app->vt, -half); return; }
        if (sym == SDLK_HOME)     { crt_gl_notify_activity(crt); vterm_scroll_view(&app->vt, VTERM_SCROLLBACK_LINES); return; }
        if (sym == SDLK_END)      { crt_gl_notify_activity(crt); vterm_scroll_to_bottom(&app->vt); return; }
    }

    /* Ctrl+A..Z */
    if (ctrl && !alt && sym >= SDLK_a && sym <= SDLK_z) {
        uint8_t c = (uint8_t)(sym - SDLK_a + 1);
        crt_gl_notify_activity(crt);
        vterm_scroll_to_bottom(&app->vt);
        app_send_bytes(app, &c, 1);
        return;
    }
    /* Alt+A..Z */
    if (alt && !ctrl && sym >= SDLK_a && sym <= SDLK_z) {
        uint8_t seq[2] = { 0x1B, (uint8_t)sym };
        crt_gl_notify_activity(crt);
        vterm_scroll_to_bottom(&app->vt);
        app_send_bytes(app, seq, 2);
        return;
    }

    int xmod = 1 + (shift ? 1 : 0) + (alt ? 2 : 0) + (ctrl ? 4 : 0);
    char seq[16];

    switch (sym) {
    case SDLK_RETURN:
    case SDLK_KP_ENTER:  crt_gl_notify_activity(crt); send_str(app, "\r"); return;
    case SDLK_BACKSPACE: crt_gl_notify_activity(crt); send_str(app, "\x7f"); return;
    case SDLK_TAB:       crt_gl_notify_activity(crt); send_str(app, shift ? "\x1b[Z" : "\t"); return;
    case SDLK_ESCAPE:    crt_gl_notify_activity(crt); send_str(app, "\x1b"); return;

    case SDLK_UP:
        crt_gl_notify_activity(crt);
        if (xmod > 1) { snprintf(seq, sizeof(seq), "\x1b[1;%dA", xmod); send_str(app, seq); }
        else send_str(app, app->vt.app_cursor_keys ? "\x1bOA" : "\x1b[A");
        return;
    case SDLK_DOWN:
        crt_gl_notify_activity(crt);
        if (xmod > 1) { snprintf(seq, sizeof(seq), "\x1b[1;%dB", xmod); send_str(app, seq); }
        else send_str(app, app->vt.app_cursor_keys ? "\x1bOB" : "\x1b[B");
        return;
    case SDLK_RIGHT:
        crt_gl_notify_activity(crt);
        if (xmod > 1) { snprintf(seq, sizeof(seq), "\x1b[1;%dC", xmod); send_str(app, seq); }
        else send_str(app, app->vt.app_cursor_keys ? "\x1bOC" : "\x1b[C");
        return;
    case SDLK_LEFT:
        crt_gl_notify_activity(crt);
        if (xmod > 1) { snprintf(seq, sizeof(seq), "\x1b[1;%dD", xmod); send_str(app, seq); }
        else send_str(app, app->vt.app_cursor_keys ? "\x1bOD" : "\x1b[D");
        return;

    case SDLK_HOME:     crt_gl_notify_activity(crt); send_str(app, "\x1b[H"); return;
    case SDLK_END:      crt_gl_notify_activity(crt); send_str(app, "\x1b[F"); return;
    case SDLK_INSERT:   crt_gl_notify_activity(crt); send_str(app, "\x1b[2~"); return;
    case SDLK_DELETE:   crt_gl_notify_activity(crt); send_str(app, "\x1b[3~"); return;
    case SDLK_PAGEUP:   crt_gl_notify_activity(crt); send_str(app, "\x1b[5~"); return;
    case SDLK_PAGEDOWN: crt_gl_notify_activity(crt); send_str(app, "\x1b[6~"); return;

    case SDLK_F1:  crt_gl_notify_activity(crt); send_str(app, "\x1bOP"); return;
    case SDLK_F2:  crt_gl_notify_activity(crt); send_str(app, "\x1bOQ"); return;
    case SDLK_F3:  crt_gl_notify_activity(crt); send_str(app, "\x1bOR"); return;
    case SDLK_F4:  crt_gl_notify_activity(crt); send_str(app, "\x1bOS"); return;
    case SDLK_F5:  crt_gl_notify_activity(crt); send_str(app, "\x1b[15~"); return;
    case SDLK_F6:  crt_gl_notify_activity(crt); send_str(app, "\x1b[17~"); return;
    case SDLK_F7:  crt_gl_notify_activity(crt); send_str(app, "\x1b[18~"); return;
    case SDLK_F8:  crt_gl_notify_activity(crt); send_str(app, "\x1b[19~"); return;
    case SDLK_F9:  crt_gl_notify_activity(crt); send_str(app, "\x1b[20~"); return;
    case SDLK_F10: crt_gl_notify_activity(crt); send_str(app, "\x1b[21~"); return;
    case SDLK_F12: crt_gl_notify_activity(crt); send_str(app, "\x1b[24~"); return;
    default: break;
    }
}

static void print_usage(const char *prog) {
    printf("RetroGlass %s — Vintage CRT & Teleprinter Terminal Emulator\n"
           "Usage: %s [options]\n\n"
           "Options:\n"
           "  -t, --term <name> Terminal skin: vt430 | vt100 | vt220 | vt240 | vt52 | vt05 | la30 | vtrek | amiga\n"
           "                    (default: vt430; sets bezel, phosphor/paper, CRT shader & authentic font)\n"
           "  -s, --shell       Start a local login shell ($SHELL) on a PTY (default mode)\n"
           "  -D, --device <d>  Connect to a hardware serial port (e.g. /dev/ttyACM0 or /dev/ttyUSB0)\n"
           "  -b, --baud <N>    Serial baud rate for -D/--device (300..921600, default: 115200)\n"
           "  -c, --color       Hybrid color mode: keep primary phosphor + show ANSI/256/TrueColor\n"
           "  -a, --auto        Auto-Zoom: zoom into 4:3 CRT on typing, zoom out to bezel after 3s idle\n"
           "  --no-bezel        Hide terminal front bezel (frameless CRT)\n"
           "  --no-crt          Disable CRT curvature/scanlines/bloom\n"
           "  --cols <N>        Terminal columns 40..132 (default: 80)\n"
           "  --rows <N>        Terminal rows 12..50 (default: 24)\n"
           "  --headless        No GUI; attach PTY/serial directly to stdin/stdout (Ctrl-] quits)\n"
           "  -v, --version     Show version and exit\n"
           "  -h, --help        Show this help\n\n"
           "GUI Hotkeys:\n"
           "  Ctrl+Shift+1..9   Switch terminal (VT-430/VT100/VT220/VT240/VT52/VT05/LA30/VTREK/Amiga 1084S)\n"
           "  Ctrl+Shift+0      Toggle Hybrid Color mode (primary phosphor + ANSI/256/TrueColor)\n"
           "  Ctrl+Shift+A      Toggle Auto-Zoom mode (zoom in on typing, zoom out after 3s idle)\n"
           "  Ctrl+Shift+B      Toggle terminal bezel on/off\n"
           "  Ctrl+Shift+C      Toggle CRT shader effects\n"
           "  Ctrl+Shift+R      Reset terminal (and send serial BREAK in -D mode)\n"
           "  Mouse Wheel       Scroll back/forward through screen history (2000 lines)\n"
           "  Shift+PgUp/PgDn   Scroll back/forward half a page (Shift+Home/End: top/bottom)\n"
           "  Shift+F11         Animated Zoom in/out on the 4:3 CRT tube (hides bezel)\n"
           "  F11 / Alt+Enter   Toggle Fullscreen\n",
           RETROGLASS_VERSION, prog);
}

int main(int argc, char **argv) {
    const char *serial_dev = NULL;
    int serial_baud        = 115200;
    bool explicit_shell    = false;
    bool auto_zoom         = false;
    crt_term_t term        = CRT_TERM_VT430;
    bool color_ov          = false;
    bool bezel_on          = true;
    int cols = 80, rows = 24;
    bool crt_on            = true;
    bool headless          = false;

    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-h") || !strcmp(argv[i], "--help")) {
            print_usage(argv[0]);
            return 0;
        } else if (!strcmp(argv[i], "-v") || !strcmp(argv[i], "--version")) {
            printf("RetroGlass %s\n", RETROGLASS_VERSION);
            return 0;
        } else if ((!strcmp(argv[i], "-D") || !strcmp(argv[i], "--device")) && i + 1 < argc) {
            serial_dev = argv[++i];
        } else if ((!strcmp(argv[i], "-b") || !strcmp(argv[i], "--baud")) && i + 1 < argc) {
            serial_baud = atoi(argv[++i]);
        } else if (!strcmp(argv[i], "-s") || !strcmp(argv[i], "--shell")) {
            explicit_shell = true;
        } else if (!strcmp(argv[i], "-a") || !strcmp(argv[i], "--auto")) {
            auto_zoom = true;
        } else if ((!strcmp(argv[i], "-t") || !strcmp(argv[i], "--term")) && i + 1 < argc) {
            const char *t = argv[++i];
            if (!crt_parse_term(t, &term)) {
                fprintf(stderr, "Unknown terminal '%s'. Valid: vt430, vt100, vt220, vt240, vt52, vt05, la30, vtrek, amiga\n", t);
                return 1;
            }
        } else if (!strcmp(argv[i], "-c") || !strcmp(argv[i], "--color")) {
            color_ov = true;
        } else if (!strcmp(argv[i], "--no-bezel")) {
            bezel_on = false;
        } else if (!strcmp(argv[i], "--cols") && i + 1 < argc) {
            cols = atoi(argv[++i]);
        } else if (!strcmp(argv[i], "--rows") && i + 1 < argc) {
            rows = atoi(argv[++i]);
        } else if (!strcmp(argv[i], "--no-crt")) {
            crt_on = false;
        } else if (!strcmp(argv[i], "--headless")) {
            headless = true;
        } else {
            fprintf(stderr, "Unknown option: %s\n", argv[i]);
            return 1;
        }
    }

    if (explicit_shell && serial_dev) {
        fprintf(stderr, "Error: -s/--shell and -D/--device cannot be combined\n");
        return 1;
    }

    bool shell_mode = (serial_dev == NULL);
    int clamped_cols = cols < 40 ? 40 : (cols > VTERM_MAX_COLS ? VTERM_MAX_COLS : cols);
    int clamped_rows = rows < 12 ? 12 : (rows > VTERM_MAX_ROWS ? VTERM_MAX_ROWS : rows);

    rg_app_t *app = calloc(1, sizeof(rg_app_t));
    if (!app) return 1;
    app->running     = true;
    app->headless    = headless;
    app->serial_dev  = serial_dev;
    app->serial_baud = serial_baud;
    app->shell_mode  = shell_mode;
    app->io_fd       = -1;

    if (shell_mode) {
        app->io_fd = spawn_login_shell(clamped_cols, clamped_rows, &app->shell_pid);
    } else {
        app->io_fd = open_serial_port(serial_dev, serial_baud);
    }
    if (app->io_fd < 0) {
        free(app);
        return 1;
    }

    if (headless) {
        signal(SIGINT, on_sigint);
        bool is_tty = isatty(STDIN_FILENO);
        struct termios orig_tio;
        if (is_tty) {
            tcgetattr(STDIN_FILENO, &orig_tio);
            struct termios raw = orig_tio;
            raw.c_lflag &= (tcflag_t)~(ICANON | ECHO | ISIG);
            raw.c_iflag &= (tcflag_t)~(ICRNL | IXON);
            raw.c_cc[VMIN] = 0;
            raw.c_cc[VTIME] = 1;
            tcsetattr(STDIN_FILENO, TCSANOW, &raw);
        } else {
            int fl = fcntl(STDIN_FILENO, F_GETFL, 0);
            fcntl(STDIN_FILENO, F_SETFL, fl | O_NONBLOCK);
        }

        pthread_t th;
        pthread_create(&th, NULL, io_thread_fn, app);

        uint8_t inbuf[64];
        while (app->running && !g_sigint) {
            ssize_t r = read(STDIN_FILENO, inbuf, sizeof(inbuf));
            if (r > 0) {
                for (ssize_t k = 0; k < r; k++) {
                    if (inbuf[k] == 0x1D) { /* Ctrl-] quits */
                        app->running = false;
                        break;
                    }
                    uint8_t ch = (inbuf[k] == '\n') ? '\r' : inbuf[k];
                    app_send_bytes(app, &ch, 1);
                }
            } else if (r == 0 && !is_tty) {
                struct timespec ts = { 1, 0 };
                nanosleep(&ts, NULL);
                app->running = false;
            } else {
                struct timespec ts = { 0, 10000000L };
                nanosleep(&ts, NULL);
            }
        }

        app->running = false;
        pthread_join(th, NULL);
        if (is_tty) tcsetattr(STDIN_FILENO, TCSANOW, &orig_tio);
        close(app->io_fd);
        if (app->shell_pid > 0) {
            kill(app->shell_pid, SIGHUP);
            waitpid(app->shell_pid, NULL, 0);
        }
        free(app);
        return 0;
    }

    /* GUI Mode: SDL2 + OpenGL 3.3 Core Retro CRT */
    font_set_force_uppercase(false);
    vterm_init(&app->vt, clamped_cols, clamped_rows, vterm_reply_cb, app);
    int tex_w = app->vt.cols * 16;
    int tex_h = app->vt.rows * 32;

    crt_gl_t crt;
    if (!crt_gl_init(&crt, tex_w, tex_h, term)) {
        vterm_destroy(&app->vt);
        close(app->io_fd);
        if (app->shell_pid > 0) {
            kill(app->shell_pid, SIGHUP);
            waitpid(app->shell_pid, NULL, 0);
        }
        free(app);
        return 1;
    }
    crt.color_override = color_ov;
    crt.bezel_enabled  = bezel_on;
    crt.crt_enabled    = crt_on;
    crt.auto_zoom      = auto_zoom;
    crt.term_rows      = app->vt.rows;
    update_window_title(app, &crt, 0);

    uint8_t *rgba = calloc((size_t)tex_w * (size_t)tex_h * 4, 1);
    SDL_StartTextInput();

    pthread_t th;
    pthread_create(&th, NULL, io_thread_fn, app);

    uint64_t last_ms = SDL_GetTicks64();
    int last_scroll_off = 0;
    while (app->running) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) {
                app->running = false;
            } else if (ev.type == SDL_WINDOWEVENT &&
                       (ev.window.event == SDL_WINDOWEVENT_SIZE_CHANGED ||
                        ev.window.event == SDL_WINDOWEVENT_RESIZED)) {
                int dw = 0, dh = 0;
                SDL_GL_GetDrawableSize(crt.win, &dw, &dh);
                crt_gl_resize(&crt, dw, dh);
            } else if (ev.type == SDL_KEYDOWN) {
                handle_keydown(app, &crt, &ev.key);
            } else if (ev.type == SDL_TEXTINPUT) {
                SDL_Keymod km = SDL_GetModState();
                if (!(km & KMOD_CTRL) && !(km & KMOD_LALT)) {
                    crt_gl_notify_activity(&crt);
                    vterm_scroll_to_bottom(&app->vt);
                    app_send_bytes(app, (const uint8_t *)ev.text.text, strlen(ev.text.text));
                }
            } else if (ev.type == SDL_MOUSEWHEEL) {
                int dy = ev.wheel.y;
                if (ev.wheel.direction == SDL_MOUSEWHEEL_FLIPPED) {
                    dy = -dy;
                }
                if (dy != 0) {
                    crt_gl_notify_activity(&crt);
                    vterm_scroll_view(&app->vt, dy * 3);
                }
            }
        }

        int scroll_off = vterm_get_view_offset(&app->vt, NULL);
        if (scroll_off != last_scroll_off) {
            update_window_title(app, &crt, scroll_off);
            last_scroll_off = scroll_off;
        }

        uint64_t now_ms = SDL_GetTicks64();
        float dt = (float)(now_ms - last_ms) / 1000.0f;
        if (dt > 0.1f) dt = 0.016f;
        last_ms = now_ms;

        bool blink_on = ((now_ms / 500ULL) & 1ULL) == 0;
        if (crt.term == CRT_TERM_LA30) {
            double pline = 0.0;
            vterm_get_paper_state(&app->vt, &pline, &crt.head_col, &crt.head_visible);
            crt.paper_line = (float)pline;
        }
        vterm_render_rgba(&app->vt, rgba, blink_on, crt_term_font_style(crt.term));
        crt_gl_upload_frame(&crt, rgba);

        crt_leds_t leds;
        memset(&leds, 0, sizeof(leds));
        leds.power_on  = true;
        leds.online    = app->running && app->online;
        leds.uart_act  = (app->rx_ticks > 0 || app->tx_ticks > 0);
        leds.caps_lock = (SDL_GetModState() & KMOD_CAPS) != 0;
        if (app->rx_ticks > 0) app->rx_ticks--;
        if (app->tx_ticks > 0) app->tx_ticks--;

        crt_gl_render(&crt, dt, &leds);
    }

    SDL_StopTextInput();
    app->running = false;
    pthread_join(th, NULL);
    free(rgba);
    crt_gl_destroy(&crt);
    vterm_destroy(&app->vt);
    close(app->io_fd);
    if (app->shell_pid > 0) {
        kill(app->shell_pid, SIGHUP);
        waitpid(app->shell_pid, NULL, 0);
    }
    free(app);
    return 0;
}
