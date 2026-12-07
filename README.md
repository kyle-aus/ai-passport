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

## How it works

| File | Role |
| --- | --- |
| `main/main.c` | Startup, input queue (buttons + voice), 60 Hz game ticks, 30 fps frames |
| `main/game.c` | Game rules, collision, the dino sprite, procedural obstacles and scenery |
| `main/gfx.c` | Landscape renderer: the frame is drawn in 40-row strips into two DMA buffers so SPI transfer overlaps drawing; 5x7 font |
| `main/sfx.c` | One audio task owns the ES8311: reads the mic in 10 ms frames, synthesizes sound effects, runs the voice trigger |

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

The USB log prints fps, mic levels (`env` = current, `floor` = room noise,
`trigger` = level needed to jump) and free heap every 2 s while USB is connected.

Measured on the device: steady 30 fps, about 216 KB of internal RAM free, and
an app image of about 370 KB.
