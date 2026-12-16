<p align="center">
  <img src="docs/logo.png" alt="RetroGlass — Vintage CRT & Teleprinter Terminal Emulator" width="900">
</p>

<p align="center">
  <strong>A fast, lightweight, C11 + OpenGL 3.3 vintage CRT &amp; teleprinter terminal emulator for geeks, retro-computing fans, and serial console tinkerers.</strong>
</p>

RetroGlass wraps your daily Linux shell (`$SHELL`) or any hardware serial port (`/dev/ttyUSB0`, `/dev/ttyACM0`, ...) inside **9 lovingly crafted vintage, retro-futuristic, and sci-fi terminals** — complete with photorealistic faceplates, authentic period phosphors, dual-FBO burn-in persistence, anti-aliased CRT scanlines, animated 4:3 zoom, Nerd Fonts support, and even continuous greenbar tractor-feed paper.

<p align="center">
  <img src="docs/screenshots/vt430_neon.png" alt="RetroGlass VT-430 Neonlights" width="680">
</p>

---

## Terminal Skins Gallery

Switch between all **9 terminals live** at any time with `Ctrl+Shift+1` .. `Ctrl+Shift+9`, or launch directly with `-t <name>`:

| **VT-430 Neonlights (`-t vt430`)** | **Commodore 1084S / Amiga 1.3 (`-t amiga`)** | **VTREK Starfleet LCARS (`-t vtrek`)** |
| :---: | :---: | :---: |
| ![VT-430 Neonlights](docs/screenshots/vt430_neon.png) | ![Commodore 1084S Amiga Workbench 1.3](docs/screenshots/amiga_1084s.png) | ![VTREK LCARS](docs/screenshots/vtrek_lcars.png) |
| Neon-violet phosphor, animated Knight Rider Larson scanner & live status buttons | Authentic 1084S faceplate, full-screen Workbench 1.3 `AmigaShell`, Topaz 8 font & orange cursor | 24th-century Okuda LCARS panel, flat amber-gold glass & live telemetry pills |

| **DEC VT100 — 1978 (`-t vt100`)** | **DEC VT220 — 1983 (`-t vt220`)** | **DEC VT240 / VR201 — 1983 (`-t vt240`)** |
| :---: | :---: | :---: |
| ![DEC VT100](docs/screenshots/dec_vt100.png) | ![DEC VT220](docs/screenshots/dec_vt220.png) | ![DEC VT240](docs/screenshots/dec_vt240.png) |
| Classic P4 cool blue-white phosphor & iconic asymmetric sculpted hood | Crisp P31 green phosphor, chamfered DEC putty bezel & live green `PWR` LED | Warm P3 amber phosphor on the geometric VR201 monitor |

| **DEC VT52 DECscope — 1975 (`-t vt52`)** | **DEC VT05 — 1970 (`-t vt05`)** | **DEC LA30 DECwriter — 1970 (`-t la30`)** |
| :---: | :---: | :---: |
| ![DEC VT52](docs/screenshots/dec_vt52.png) | ![DEC VT05](docs/screenshots/dec_vt05.png) | ![DEC LA30 DECwriter](docs/screenshots/dec_la30.png) |
| 1975 DECscope with top cooling vents, charcoal side panel & 7×7 dot-matrix font | 1970 retro-futuristic trapezoidal fiberglass shell & 5×7 pale cyan-white P4 | Continuous greenbar fanfold paper, sprocket holes, fold creases & moving print head |

---

## Origin Story & Historical Context

RetroGlass did not start out as a standalone Linux terminal emulator.

It was originally born as the graphical CRT front-end for an instruction-level simulator of the **PDP-430** — a homebrew retro-computing platform built around a **Texas Instruments MSP430FR5994** (a 20-bit MSP430X microcontroller with 256 KB of non-volatile FRAM and 8 KB of SRAM) running **RT-11/430**, a modern reimagining of Digital Equipment Corporation's classic **RT-11** single-user real-time operating system originally created in 1973 for the **PDP-11** minicomputer.

What started as a simple green-phosphor window for watching RT-11 boot messages quickly spiraled into an obsession with terminal history:
1. First came accurate **DEC VT100 (1978)**, **VT220 / VT240 (1983)**, **VT52 (1975)**, and **VT05 (1970)** bezels and period-accurate phosphor curves (P4, P31, P3) with `cool-retro-term`-inspired scanlines, bloom, and persistence.
2. Then came the **DEC LA30 DECwriter (1970)** — trading glowing glass for continuous greenbar tractor-feed paper scrolling out from a brushed-steel tear bar with a live mechanical print-head carriage.
3. Next came pure sci-fi & 80s nostalgia: the **VT-430 Neonlights** (complete with a KITT Larson scanner), the **VTREK LCARS** subspace console, and the **Commodore 1084S** running a full-screen **Amiga Workbench 1.3 `AmigaShell`** with the genuine Kickstart 1.3 **Topaz 8** bitmap font.
4. Finally, once hardware serial port support (`-D`), local POSIX PTY shell support (`-s`), Nerd Fonts fallback, hybrid TrueColor (`-c`), and cinematic Auto-Zoom (`-a`) were added, the terminal engine had outgrown the simulator and deserved a life of its own.

**RetroGlass** is that standalone spin-off: zero emulator bloat, pure C11 speed, and maximum retro joy for your everyday shell or embedded UART bench.

---

## Features

- **Native Local Shell (Default)** — launches your `$SHELL` login shell on a POSIX PTY (`TERM=xterm-256color`) with natural uppercase/lowercase, UTF-8, and clean window exit on `exit`.
- **Hardware Serial Console (`-D`, `-b`)** — connects directly to `/dev/ttyUSB*`, `/dev/ttyACM*`, or any UART device (`300..921600` baud, 8N1 raw `termios`, `DTR`/`RTS` asserted for USB-CDC boards, `Ctrl+Shift+R` sends serial `BREAK`).
- **9 Authentic & Sci-Fi Terminal Skins** — switchable live with `Ctrl+Shift+1..9`:
  - `vt430`, `vt100`, `vt220`, `vt240`, `vt52`, `vt05`, `la30`, `vtrek`, `amiga` (aliases: `1084s`, `wb13`, `lcars`, `decwriter`).
- **OpenGL 3.3 Core Multi-Pass CRT Pipeline**:
  - Dual-FBO phosphor persistence (*burn-in* decay tuned per phosphor).
  - Barrel curvature, rounded tube mask, phosphor bloom, ambient glass reflection, subtle glowing-line sweep, and **derivative anti-aliased scanlines** (`fwidth`) for zero moiré at any scale.
- **Hybrid Color Mode (`-c, --color` / `Ctrl+Shift+0`)**:
  - Preserves each terminal's iconic primary phosphor (or Workbench 1.3 blue/white) for default text, cursor, and glass background while rendering explicit **ANSI 16**, **xterm-256**, and **24-bit TrueColor** sequences in vivid RGB.
- **Animated 4:3 CRT Zoom (`Shift+F11`) & Auto-Zoom (`-a, --auto` / `Ctrl+Shift+A`)**:
  - Smooth cubic ease-in-out zoom that glides the bezel off-screen until the 4:3 CRT fills 100% of the window/display.
  - In **Auto-Zoom** mode, RetroGlass opens showing the full terminal bezel, smoothly zooms into the 4:3 CRT the moment you start typing, and glides back out to the full bezel after **3 seconds** of keyboard inactivity.
- **Authentic Bitmap Fonts + Optional Topaz & Nerd Fonts Support**:
  - Built-in period-accurate DEC fonts for every classic terminal.
  - Dynamic **FreeType2 + Fontconfig** engine that automatically detects system-installed **Amiga Topaz** fonts (for `-t amiga`) as well as **Nerd Fonts**, Powerline separators (`U+E0B0..U+E0D4`), box drawing, Braille (`U+2800..U+28FF`), and extended Unicode with a 1,024-glyph cache.
- **2,000-Line Scrollback Buffer** — Mouse wheel (`±3` lines), `Shift+PgUp/PgDn/Home/End`, live phosphor scrollbar indicator, and automatic return to bottom on input.

---

## Requirements & Building

### Dependencies

RetroGlass is written in **C11** with minimal native dependencies: `gcc`, `make`, `pkg-config`, `SDL2`, `GLEW`, `OpenGL`, `libpng`, `FreeType2`, and `Fontconfig`.

- **Ubuntu / Debian**:
  ```bash
  sudo apt install build-essential pkg-config libsdl2-dev libglew-dev libgl-dev libpng-dev libfreetype-dev libfontconfig-dev
  ```
- **Fedora / openSUSE**:
  ```bash
  # Fedora
  sudo dnf install gcc make pkgconf-pkg-config SDL2-devel glew-devel mesa-libGL-devel libpng-devel freetype-devel fontconfig-devel
  # openSUSE
  sudo zypper install gcc make pkg-config libSDL2-devel glew-devel Mesa-libGL-devel libpng16-devel freetype2-devel fontconfig-devel
  ```
- **Arch Linux**:
  ```bash
  sudo pacman -S base-devel pkgconf sdl2 glew mesa libpng freetype2 fontconfig
  ```

### Build & Install

```bash
git clone https://github.com/713avo/retroglass.git
cd retroglass
make
./retroglass
```

Optional system-wide installation (installs `/usr/local/bin/retroglass`, bezels under `/usr/local/share/retroglass`, and `man retroglass`):

```bash
sudo make install
```

### Optional: Installing Amiga Topaz & Nerd Fonts

RetroGlass does **not** redistribute third-party proprietary or non-commercial fonts. Instead, it automatically detects them from your system via **Fontconfig**:

- **Authentic Amiga Topaz 8 (`-t amiga`)**:
  1. Download a Topaz TrueType font (such as `TopazPlus_a500_v1.0.ttf` or `Topaz_a500_v1.0.ttf` from [Trueschool / Aminet](https://www.trueschool.org/) or your favorite Amiga font archive).
  2. Copy the `.ttf` file into your user fonts directory and refresh the font cache:
     ```bash
     mkdir -p ~/.local/share/fonts
     cp TopazPlus_a500_v1.0.ttf ~/.local/share/fonts/
     fc-cache -fv
     ```
  3. Launch `./retroglass -t amiga` — RetroGlass will automatically discover Topaz via Fontconfig and render the `AmigaShell` title bar and terminal text with authentic Kickstart 1.3 serifs (if Topaz is not installed, it falls back cleanly to the built-in 8×16 bitmap font).
- **Nerd Fonts / Powerline icons**: install any monospace [Nerd Font](https://www.nerdfonts.com/) (e.g. `JetBrainsMono Nerd Font`, `MesloLGS NF`, or `Hack Nerd Font`) into `~/.local/share/fonts/` and run `fc-cache -fv`. RetroGlass will automatically pick up Powerline prompts and icons.

---

## Usage Examples

```bash
# Default VT-430 Neonlights login shell with Auto-Zoom and Hybrid Color
./retroglass -a -c

# Commodore 1084S + Amiga Workbench 1.3 (Topaz 8) with Auto-Zoom
./retroglass -t amiga -a

# Starfleet LCARS console with Hybrid TrueColor
./retroglass -t vtrek -c

# DEC VT100 connected to a real USB serial board at 115200 baud
./retroglass -t vt100 -D /dev/ttyACM0 -b 115200

# DEC LA30 DECwriter continuous greenbar paper shell
./retroglass -t la30
```

---

## Command-Line Options

| Option | Description |
|---|---|
| `-t, --term <name>` | Terminal skin: `vt430` (default), `vt100`, `vt220`, `vt240`, `vt52`, `vt05`, `la30`, `vtrek`, `amiga` |
| `-s, --shell` | Start a local login shell (`$SHELL`) on a PTY (**default mode**) |
| `-D, --device <dev>` | Connect to a hardware serial port (e.g. `/dev/ttyACM0`, `/dev/ttyUSB0`) |
| `-b, --baud <N>` | Serial baud rate for `-D` (`300..921600`, default: `115200`) |
| `-c, --color` | Hybrid color mode: preserve primary phosphor + render ANSI 16 / 256 / 24-bit TrueColor |
| `-a, --auto` | Auto-Zoom: smoothly zoom into 4:3 CRT on typing, zoom back out to bezel after 3 s idle |
| `--no-bezel` | Start without the front bezel (frameless 4:3 CRT) |
| `--no-crt` | Disable CRT curvature, scanlines, and bloom |
| `--cols <N>` | Terminal columns `40..132` (default: `80`) |
| `--rows <N>` | Terminal rows `12..50` (default: `24`) |
| `--headless` | Headless mode: bridge PTY/serial directly to `stdin`/`stdout` (`Ctrl-]` quits) |
| `-v, --version` | Print version and exit |
| `-h, --help` | Print help and exit |

---

## Keyboard & Mouse Shortcuts

| Shortcut | Action |
|---|---|
| `Ctrl+Shift+1..9` | Switch terminal skin live (`vt430`, `vt100`, `vt220`, `vt240`, `vt52`, `vt05`, `la30`, `vtrek`, `amiga`) |
| `Ctrl+Shift+0` | Toggle Hybrid Color mode (primary phosphor + ANSI 16 / 256 / TrueColor) |
| `Ctrl+Shift+A` | Toggle Auto-Zoom mode on/off |
| `Ctrl+Shift+B` | Show / hide terminal bezel |
| `Ctrl+Shift+C` | Toggle CRT shader effects |
| `Ctrl+Shift+R` | Reset terminal screen (and send serial `BREAK` in `-D` mode) |
| `Mouse Wheel` | Scroll back / forward through the 2,000-line history buffer |
| `Shift+PgUp` / `PgDn` | Scroll half a page (`Shift+Home` / `Shift+End` to jump to top/bottom) |
| `Shift+F11` | Animated Zoom in/out on the 4:3 CRT tube |
| `F11` / `Alt+Enter` | Toggle Fullscreen |

---

## Trademarks & Disclaimers

- **RetroGlass** is an independent, non-commercial hobbyist and open-source homage to vintage computing and sci-fi terminals. It is **not** affiliated with, endorsed by, or sponsored by Digital Equipment Corporation (DEC / HPE), Commodore, Amiga, Paramount / CBS, or any other rights holder.
- All product names, logos, and visual references — including *DEC*, *VT05*, *VT52*, *VT100*, *VT220*, *VT240*, *LA30 DECwriter*, *RT-11*, *PDP-11*, *Commodore 1084S*, *Amiga*, *Workbench*, *Topaz*, *Star Trek*, and *LCARS* — are trademarks or registered trademarks of their respective owners, referenced here solely for historical tribute and educational enjoyment.
- All code, GLSL shaders, and bezel artwork distributed in this repository are original works created for RetroGlass. No third-party fonts or copyrighted photographs are redistributed.
- RetroGlass dynamically links against standard open-source system libraries: **SDL2** (zlib), **GLEW** (BSD/MIT), **OpenGL/Mesa** (MIT), **libpng** (libpng), **FreeType2** (FTL/GPLv2), **Fontconfig** (MIT), and **glibc** (LGPL-2.1+).

---

## License

Released under the [MIT License](LICENSE).

---

<p align="center">
  <em>Dedicated to the humming cathode-ray tubes, the clatter of tractor-feed teleprinters, the gentle glow of green, amber, and blue-white phosphor in darkened rooms — and to every engineer, hacker, sysadmin, and dreamer who spent, and still spends, countless unforgettable hours staring into a blinking cursor.</em>
</p>
