# Zentris

A Tetris parody for the Miyoo Mini (Onion OS) and similar handhelds, drawn as a 320x240 frame.
The game always hands you the piece you need to clear lines — it just won't tell you where it goes.

**Play it in the browser:** https://jaronimoe.github.io/zentris/

Status: fully playable in the desktop simulator and the browser. The Miyoo Mini port builds as
an Onion OS app and waits for its first run on real hardware (see [Roadmap](#roadmap)). The
earlier port to the birch console (Raspberry Pico 2 W) is frozen: it stays in the repo but
gets no new features; tag `birch-final` marks its last maintained version.

## Roadmap

| # | Milestone | Status |
|---|-----------|--------|
| 1 | C++ game core + SDL desktop simulator, classic layout | done |
| 2 | Oracle picks every piece (clean clears first, otherwise fill the lowest gap without a hole) | done |
| 3 | Clean streak multiplier, the oracle's speech bubble, saved records | done |
| — | Game modes (MELLOW / RUSH / ZENLESS) with records per mode | done |
| — | ZERO EFFORT mode: pieces spawn lined up, every clear is a 4-line clear | done |
| — | NO MERCY mode: the oracle deals the worst piece, tucks and spins considered | done |
| — | Browser player with on-screen touch controls, published to GitHub Pages | done |
| — | Pause menu (resume / help / quit) and a help screen with each platform's controls and the modes | done |
| 4 | Pico 2 W port: a game on the birch console, stick and buttons, records in flash | frozen at tag `birch-final` — never run on hardware |
| 5 | Touch on the device's menus | dropped with the birch port |
| 6 | Content for the NEXT window (a micro game or animated pixels) | idea pending |
| 7 | Miyoo Mini port: an Onion OS app, framebuffer + evdev, records in the app folder | built — not yet run on hardware |
| 8 | 8-bit sound effects and adaptive chiptune music (10 stages that build with the level) | done in the simulator and the browser; Miyoo Mini built — not yet heard on hardware |

## The oracle

When a piece is about to spawn, the oracle tries every piece in every rotation and column
(straight drops reachable along the spawn row) on the current board:

1. If any piece can clear lines, you get one of the pieces that clears the most, preferring
   clears that leave no new hole. A stack-shape score (low, flat) also rules out clears that
   leave a tower; the rest are picked at random.
2. Otherwise you get a random piece among those that fill the lowest gap without creating a
   hole (if no piece can avoid a hole, among those that create the fewest).

It decides only after the previous piece landed and its lines cleared, so there is no preview.
Its intended spot is kept secret; press **H** in the simulator to outline it (debug).

### ZERO EFFORT

In ZERO EFFORT the oracle plans a whole cycle instead: it picks a random well column, fills
the bottom four rows around it with pieces that each land flush (never a hole), then deals an
I for the well, which clears all four rows. From an empty board that is nine pieces and the I,
and the board is empty again. Every piece spawns already turned and lined up over its spot, so
doing nothing at all (or only dropping) scores a 4-line clear every ten pieces.

The player keeps full control. When a piece lands somewhere else, the oracle plans again from
the new board if it can still become a 4-line clear (nothing in a free column for the well,
nothing above the bottom four rows, no holes); otherwise the normal oracle takes over, still
with lined-up pieces, until the board allows a cycle again. In simulations after one piece put
off the plan, 4-line clears came back within 20 pieces most of the time and always within 80.
The plan comes from a small depth-first search over the column heights with a step budget and
a cache of dead ends, so a replan stays well under a millisecond on a desktop.

### NO MERCY

The opposite: the oracle deals the worst piece it can. For each piece it finds the best spot
the player can really reach, searching every move, soft drop and rotation (with SRS wall
kicks) from the spawn, so tucks under overhangs and spins count. Timing is ignored, which
errs in the player's favour at high gravity. The piece whose best spot is worst by the board
heuristic is the worst piece; the oracle deals one of the worst two at random, and never the
same piece three times in a row. Its secret target is that piece's best spot. The oracle has
spiteful lines of its own in this mode.

It is harsh: S, Z and O make up about three quarters of the pieces, and the greedy test bot
(straight drops only) tops out after about 30 pieces without a line. One choice takes about
0.1 ms on a desktop.

## Layout

```
src/core/            hardware-independent C++17 game core (shared by every build)
  pieces.*           tetrominoes, SRS rotations and wall kicks
  board.*            10x20 well (+2 hidden rows), collisions, line clears
  game.*             states, gravity curve, lock delay, DAS, scoring
  render.*           draws the full 320x240 RGB565 frame
  gfx.*              framebuffer, 5x7 bitmap font
  oracle.*           picks the next piece and remembers where it meant it to go
  oracle_speech.*    what the oracle in the pagoda says, and when
  oracle_lines.cpp   the oracle's lines (edit freely; tests check they fit the bubble)
  storage.h          high-score persistence interface (file in the simulator)
  next_window.*      pluggable content for the NEXT box (placeholder: "?")
  soundtrack.*       adaptive chiptune music (10 stages) and sound effects
  game_sound.*       turns what happens in the game into music and sound effects
src/audio/           small chip synthesizer (pulse, triangle, noise voices); knows nothing about the game
src/platform/sdl/    desktop simulator (SDL3)
src/platform/web/    browser player: the core as WebAssembly, records in localStorage
src/platform/common/ hardware-free helpers: the records file (Miyoo), the birch port's controls, dirty bands, records blob
src/platform/miyoo/  the Miyoo Mini app: Linux framebuffer + input, Onion package files
src/platform/birch/  the game on the birch console (frozen; built inside birch's firmware)
cmake/               toolchain file for cross-compiling to the Miyoo Mini
web/                 browser player page: canvas, on-screen buttons, game loop
tools/               greedy bot, headless screenshot tool, soundtrack-to-WAV renderer, Miyoo icon generator
tests/               core tests, tests of the device helpers, audio tests
```

## Build and run

Needs CMake and SDL3 (`brew install cmake sdl3`).

```bash
cmake -S . -B build && cmake --build build -j
```

```bash
./build/zentris_sim
```

```bash
ctest --test-dir build --output-on-failure
```

```bash
mkdir -p shots && ./build/zentris_shot shots
```

The soundtrack renders to WAV files (each stage's loop, a journey through all 10 stages,
clears, gaps, game over and the control sounds):

```bash
./build/zentris_audio sounds
```

## Simulator controls

| Keyboard  | Miyoo Mini       | Action                            |
|-----------|------------------|-----------------------------------|
| ← → / A D | D-pad left/right | move (hold to auto-repeat)        |
| ↓ / S     | D-pad down       | soft drop                         |
| Space     | X, D-pad up      | hard drop                         |
| X / K     | A                | rotate clockwise                  |
| Z / J     | B, Y             | rotate counter-clockwise          |
| Enter     | START            | start / pause; choose in menus    |
| P         | SELECT           | pause; resume from the pause menu |
| H         | —                | toggle oracle target (debug)      |
| M         | R1               | sound on / off                    |
| Esc       | —                | quit simulator                    |

In menus, up/down picks and Enter (or X / K, the Miyoo Mini's START or A) chooses.

`--scale N` sets the window scale (default 3).

## Menus and help

- The title lists the modes and, below them, HELP.
- Pausing opens a menu: RESUME, HELP and QUIT. The cursor starts on RESUME, so START, START
  still pauses and resumes; the pause button resumes from any item. QUIT ends the run and goes
  back to the title. The records it beat still count, as at a game over.
- The help screen has two pages, flipped with left/right: CONTROLS (the buttons of the
  platform it runs on) and GAME MODES. START, the counter-clockwise rotate button or pause
  closes it, back to the title or the pause menu.

## Rules (current)

- Five modes, picked on the title screen with up/down (HELP sits below them), easiest
  first: ZERO EFFORT (see above, a level every 10 lines), MELLOW (a level every 10 lines,
  classic NES pace), RUSH (every 4 lines), ZENLESS (every line) and NO MERCY (see above, a
  level every 10 lines). MELLOW is selected when the game starts.
- NES-style gravity curve: 48 frames per row at level 0 down to 1 at level 29.
- Scoring: 40 / 100 / 300 / 1200 × (level + 1) × streak multiplier, +1 per soft-dropped row,
  +2 per hard-dropped row.
- Clean streak: every piece placed without creating a hole extends it, a hole resets it.
  Multiplier ×2 from 10, ×3 from 25, ×4 from 50 (shown next to the score).
- The oracle lives in the pagoda and comments on the game in a speech bubble (start, clears
  where it planned, clears it didn't plan, broken streaks, level ups, 4-line clears, game over).
- Each mode keeps its own records for score, lines, level and clean streak, each beaten on its
  own. The title screen shows the selected mode's records; at game over, numbers that beat a
  record turn orange. The simulator saves them to `~/.zentris_hiscore` (one line per mode:
  score lines level streak; in the order MELLOW, RUSH, ZENLESS, ZERO EFFORT, NO MERCY, so
  older files still load).
- 0.5 s lock delay, resets on move/rotate (max 15 per new lowest row).
- No next-piece preview: in Zentris the next piece depends on where you put this one.
- Sound: the title is quiet apart from a blip when the mode changes. The music starts with
  the game at stage 1 and moves up a stage per level until the climax at level 9; stage
  changes wait for the next bar. Clears give it a lift (a 4-line clear plays a bar of the
  next stage), a new hole a short lo-fi glitch, pause muffles it and game over winds it down.

## Web player

A static page that runs the game in the browser, with on-screen buttons for phones
(D-pad, rotate, drop, start, pause, sound) and the simulator's keys on a keyboard. The oracle's
target outline is not available there. Needs Emscripten (`brew install emscripten`).

Sound plays through Web Audio (an AudioWorklet, `web/audio-worklet.js`, fed from the game
loop at the device's own sample rate). Browsers only allow it after a user gesture, so it
starts with the first tap or key press. The speaker button or M turns it on and off, and the
page remembers the choice. An iPhone in silent mode plays no sound; that's iOS's choice.

```bash
emcmake cmake -S . -B build-web -DCMAKE_BUILD_TYPE=Release && cmake --build build-web -j
```

```bash
python3 -m http.server 8123 --directory build-web/web
```

Then open http://localhost:8123 (to try it on a phone, use this Mac's address on the same
network).

Pushes to `main` publish the player to https://jaronimoe.github.io/zentris/ via
`.github/workflows/pages.yml`; the repo's Pages source must be set to "GitHub Actions".

## On the Miyoo Mini (Onion OS)

The app draws straight into the Linux framebuffer, reads the buttons from
`/dev/input/event0` and writes its sound to OSS `/dev/dsp`, with no SDL and no libraries
besides libc. Onion starts apps with `libpadsp.so` preloaded, which passes `/dev/dsp` on to
its audioserver; the soundtrack renders at 48 kHz stereo, a rate the chip plays natively. The
device's volume keys set the volume as usual. It reads the screen size from
the driver, so one build fits the v4 (750x560) and the 640x480 models. The 320x240 frame is
drawn at 2x and centred; on the v4 that leaves black bars of 55 px at the sides and 40 px at
the top and bottom.

**Install:** `.github/workflows/miyoo.yml` builds it on every push and pull request. Download
the `Zentris-miyoo` artifact from the run, unzip it and copy its `App` folder onto the SD
card's root. Zentris then shows up under Apps. Records go to `App/Zentris/zentris_records.txt`
and each run's log to `App/Zentris/zentris.log`.

**Build locally:** needs the [Miyoo Mini toolchain](https://github.com/shauninman/union-miyoomini-toolchain)
(Linux, or Docker on a Mac) unpacked to `/opt/miyoomini-toolchain`, or pointed to with
`MIYOO_TOOLCHAIN`.

```bash
cmake -S . -B build-miyoo -DCMAKE_TOOLCHAIN_FILE=cmake/miyoomini.cmake -DCMAKE_BUILD_TYPE=Release && cmake --build build-miyoo -j
```

The app folder ends up in `build-miyoo/sdcard/App/Zentris`.

| Button          | Action                                                     |
|-----------------|------------------------------------------------------------|
| D-pad left/right| move (hold to auto-repeat)                                 |
| D-pad down      | soft drop; next mode on the title                          |
| D-pad up        | hard drop while playing; previous mode on the title        |
| A               | rotate clockwise                                           |
| B, Y            | rotate counter-clockwise                                   |
| X               | hard drop                                                  |
| START           | start / pause; choose in menus (A too)                     |
| SELECT          | pause; resume from the pause menu                          |
| R1              | sound on / off                                             |
| MENU            | tap on its own: back to Onion (MENU combos stay Onion's)   |

When the device sleeps (Onion stops the app while the screen is off), a game in progress
comes back paused. The Miyoo Mini's panel shows its framebuffer upside down, so the image is
drawn turned 180°. If it shows upside down anyway, add `--no-rotate` to `launch.sh`.

If there's no sound, `zentris.log` says why: a working start logs a `dsp:` line with the
rate, channels and buffer the driver agreed to.

## On the birch console (frozen)

This port is frozen: it stays here and should keep building, but new features (such as
sound) don't come to it. Tag `birch-final` marks its last maintained version.

On the Raspberry Pico 2 W (320x240 ST7789, analog stick, 6 buttons, touch), Zentris is one of
the games on the [birch](https://github.com/jaronimoe/birch-zentris) console: birch owns the
hardware (display, buttons, stick, flash, battery) and pulls this repo in as the submodule
`lib/zentris`. Its CMakeLists.txt builds `zentris_core`, `zentris_platform_common` and
`src/platform/birch/zentris_game.cpp`, and ZENTRIS appears in the console's menu. birch's
`ZENTRIS.md` has the build steps and a checklist for the first run on hardware.

| Button              | Action                                                   |
|---------------------|----------------------------------------------------------|
| Stick left/right    | move (hold to auto-repeat)                               |
| Stick down          | soft drop (only when pushed mostly down)                 |
| Stick up/down       | pick the mode on the title                               |
| Red (right)         | rotate clockwise                                         |
| Yellow, green       | rotate counter-clockwise                                 |
| Blue (top), stick click | hard drop; blue/yellow also pick the mode on the title |
| White               | start / pause                                            |
| Black               | pause while playing, back to the console otherwise       |

Each frame only the 8-row bands that changed go to the panel (a full frame takes ~33 ms over
SPI). Records are kept in birch's flash storage; the console's FACTORY RESET clears them.
Touch is not used.
