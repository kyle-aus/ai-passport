# kyle-aus · AI Passport apps

Apps and games for the [FoloToy AI Passport](https://github.com/FoloToy/ai-passport)
(ESP32-C3, 240x320 screen, mic + speaker, three buttons). This fork follows
FoloToy's [fork workflow](docs/fork-guide.md): `main` stays in sync with
`FoloToy/ai-passport`, and each app lives on its own `feature/<app>` branch. FoloToy's
own project overview is in [docs/README.md](docs/README.md).

## Install an app

The [`passport`](docs/assets/tools/passport) tool builds any app from this fork and
flashes it over USB. Only one app runs on the device at a time; installing another
one replaces it.

```bash
passport list                 # apps on this fork
passport install dino-hop     # build + flash (Passport on USB)
passport new space-dodge      # start a new app from FoloToy's latest main
passport monitor              # device log
```

Each app gets its own folder in `~/github/ai-passport-apps/<app>`, so switching apps
does not rebuild from scratch. Setup it expects: ESP-IDF v5.5.3 in
`~/esp/esp-idf-v5.5.3` (installed with Python 3.12) and the tool linked into your
PATH:

```bash
ln -s ~/github/ai-passport/docs/assets/tools/passport ~/.local/bin/passport
```

## Apps

### 1. Dino Hop

Branch: [`feature/dino-hop`](https://github.com/kyle-aus/ai-passport/tree/feature/dino-hop)

An original 8-bit endless runner. A little green dino with orange back spikes runs
through a sunset valley in landscape at 30 fps; jump the rocks, logs and crystals
while the world keeps speeding up.

- **Controls:** any button jumps (and starts or retries). Shouting "jump!" also
  works: the mic reacts to any short, loud sound and ignores the game's own sounds.
  Hold a button on the title screen to flip the display 180 degrees.
- **Sound:** synthesized 8-bit effects for start, jump, landing, every 100 points,
  passing your best score, and game over.
- **Saves:** best score and screen orientation are kept in flash.
- **Tech:** draws straight to the ST7789 with two DMA strip buffers (no LVGL); one
  audio task owns the ES8311 for both playback and the voice trigger.

Install: `passport install dino-hop`
