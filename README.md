# Dino Hop

An original 8-bit endless runner for the FoloToy AI Passport. A little green dino
with orange back spikes runs through a sunset valley; jump the rocks, logs and
crystals for as long as you can while the world keeps speeding up.

## How to play

| Action | Control |
| --- | --- |
| Start / retry | Press any of the three buttons, or shout "jump!" |
| Jump | Press any button, or shout "jump!" (a press just before landing is remembered) |
| Flip the screen 180 degrees | On the title screen, hold any button (the choice is saved) |

- The game runs in landscape, 320x240, at 30 fps.
- New obstacles appear as the score grows: small rocks and logs first, then big
  rocks and rock pairs from 150 points, and tall crystals from 400.
- The best score is kept in flash and survives power-off.

### Voice jump

The ESP32-C3 cannot run Espressif's speech recognition, so the mic listens for a
short, loud sound after a moment of quiet: "jump!", "hey!" or a clap all work. The
game's own sounds never trigger it. The title screen's MIC bar shows the live level;
the white tick is the trigger point. The trigger is 4x the learned room noise,
and never less than 250. Tune `MIC_MUL` and `MIC_ABS_MIN` in `main/sfx.c`.

### Sounds

Synthesized 8-bit square-wave and noise effects through the ES8311 speaker: start
jingle, jump, landing thud, a chirp every 100 points, a fanfare when you pass your
best, and a game-over tune (followed by the fanfare on a new high score).

### Battery

The top-left corner shows the battery level from the CW2017 fuel gauge.

| State | When | What you see and hear |
| --- | --- | --- |
| Normal | above 15% | Battery icon, green above 40%, yellow below |
| Low | 15% or less (clears at 18%) | Icon blinks red; "LOW BATTERY / PLEASE CHARGE SOON" on the title and game-over screens; two-tone warning beep once |
| Critical | 5% or less (clears at 8%) | Faster blink; "CHARGE NOW!"; triple beep once |
| Charging | plugged into a computer | Lightning bolt and a filling animation; no low-battery alerts |
| Full | 100% while plugged into a computer | "FULL" and "BATTERY FULL / YOU CAN UNPLUG"; rising chime when charging finishes |

A short banner also flashes during a run when the state changes. The board has
no charge-status signal: "charging" means a computer is connected over USB. On a
wall charger or power bank the percentage simply climbs and the low-battery
alerts clear by themselves. Readings are smoothed over the last three (one every
2 s), so a single odd reading never triggers an alert.

## How it works

| File | Role |
| --- | --- |
| `main/main.c` | Startup, input queue (buttons + voice), 60 Hz game ticks, 30 fps frames |
| `main/game.c` | Game rules, collision, the dino sprite, procedural obstacles and scenery |
| `main/gfx.c` | Landscape renderer: the frame is drawn in 40-row strips into two DMA buffers so SPI transfer overlaps drawing; 5x7 font |
| `main/sfx.c` | One audio task owns the ES8311: reads the mic in 10 ms frames, synthesizes sound effects, runs the voice trigger |
| `main/battery.c` | Background task that starts the fuel gauge and polls percent, voltage and USB connection every 2 s |
| `main/battery_level.c` | Smoothing and low/critical/charging/full decisions, unit-tested on the host (`tests/test_battery_level.c`) |

It uses the board's BSP (`components/bsp`) for the display, ADC buttons and codec,
and draws straight to the panel without LVGL. FoloToy's demo sources stay in `main/`
so upstream tests and merges keep working, but only the files listed in
`main/CMakeLists.txt` are built.

## Build and install

ESP-IDF v5.5.3, ESP32-C3:

```bash
idf.py build
idf.py -p /dev/cu.usbmodem2101 flash monitor
```

With the App Menu (`feature/launcher`) on the Passport, use
`passport install dino-hop` instead: it puts Dino Hop in a menu slot rather than
replacing the menu.

The USB log prints fps, mic levels (`env` = current, `floor` = room noise,
`trigger` = level needed to jump), battery (percent, mV, USB, level) and free heap
every 2 s while USB is connected.

Measured on the device: steady 30 fps, about 216 KB of internal RAM free, and
an app image of about 370 KB.
