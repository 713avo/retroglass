# Changelog

All notable changes to **RetroGlass** are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [1.0.0] - 2026-12-16

### Added
- Standalone **RetroGlass** C11 + SDL2 + OpenGL 3.3 Core terminal emulator spun off from the PDP-430 / RT-11/430 simulator front-end.
- **Default local login shell mode (`-s, --shell`)** via POSIX `forkpty()` (`TERM=xterm-256color`) with natural uppercase/lowercase and clean exit handling.
- **Hardware serial port mode (`-D, --device` & `-b, --baud`)** supporting 300..921600 baud, raw 8N1 `termios`, DTR/RTS assertion for USB-CDC devices, and `Ctrl+Shift+R` serial `BREAK`.
- **9 terminal skins** switchable live (`Ctrl+Shift+1..9`):
  - `vt430` (retro-futuristic neon-violet phosphor, animated Larson scanner & illuminated indicators)
  - `vt100` (1978 DEC VT100 P4 blue-white)
  - `vt220` (1983 DEC VT220 P31 green + live green `PWR` LED)
  - `vt240` (1983 DEC VT240 / VR201 P3 amber)
  - `vt52` (1975 DEC VT52 DECscope P4 white 7×7 dot-matrix)
  - `vt05` (1970 DEC VT05 P4 pale cyan-white 5×7 dot-matrix)
  - `la30` (1970 DEC LA30 DECwriter continuous greenbar tractor-feed paper with moving print head)
  - `vtrek` (24th-century Starfleet LCARS console with flat amber-gold glass & animated telemetry pills)
  - `amiga` (1987 Commodore 1084S-inspired procedural 3D monitor with full-screen Workbench 1.3 `AmigaShell`, automatic Fontconfig detection of system-installed Topaz 8 font, orange `#FF8800` block cursor & live green `POWER` LED)
- **Hybrid Color Mode (`-c, --color` / `Ctrl+Shift+0`)**: preserves each terminal's authentic primary phosphor while rendering ANSI 16, xterm-256, and 24-bit TrueColor sequences in vivid RGB.
- **Animated 4:3 CRT Zoom (`Shift+F11`)** and **Auto-Zoom (`-a, --auto` / `Ctrl+Shift+A`)** with 3.0 s idle timeout.
- **Nerd Fonts & extended Unicode fallback** powered by FreeType2 + Fontconfig with a 1024-glyph cache and full-height Powerline scaling.
- **2,000-line circular scrollback buffer** with mouse wheel, `Shift+PgUp/PgDn/Home/End`, and phosphor scrollbar indicator.
- **Anti-aliased CRT scanlines (`fwidth`)**, dual-FBO phosphor burn-in persistence, bloom, ambient glass reflection, and subtle glowing-line sweep.
- System-wide `make install` / `make uninstall` support and English `man/retroglass.1` manual page.
