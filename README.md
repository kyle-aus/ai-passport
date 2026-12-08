# App Menu (launcher)

Keeps up to four apps on the FoloToy AI Passport at once and asks which one to
start every time you turn it on.

## How to use it

| Action | Control |
| --- | --- |
| Pick an app | UP / DOWN (empty slots are skipped) |
| Start it | OK |
| Back to the menu | Turn the Passport off and on with the power button |

- The app you started last is highlighted and marked LAST PLAYED, so OK alone
  goes back to it.
- An app that puts the Passport to sleep (such as Pixel Aquarium's hold-OK sleep)
  wakes straight back into that app, not the menu. So does a crash or restart
  inside an app. Only a real power-on shows the menu.
- The screen dims after 30 s and turns off after 60 s on the menu; any button
  wakes it (that first press does nothing else).
- Apps keep their saved data: every app shares the same `nvs` partition, each
  under its own namespace, and switching apps never erases it.

## Installing apps

Install the menu once, then every `passport install` goes into a slot instead of
replacing what is on the Passport:

```bash
passport install launcher              # the menu (keeps saved app data)
passport install dino-hop              # an app from this fork -> first free slot
passport add pixel-aquarium.bin "Pixel Aquarium"   # a prebuilt app, e.g. a market download
passport slots                         # what is in each slot
passport install dino-hop --slot 3     # replace slot 3
passport remove dino-hop               # empty its slot
```

Reinstalling an app updates it in its own slot. The app you just installed starts
right away; the menu shows at the next power-on. `passport add` accepts both a
plain app image and a merged full-flash image from the FoloToy market (it takes
the app out of it).

## How it works

| File | Role |
| --- | --- |
| `partitions.csv` | Menu in `factory` (512 KB), `otadata`, the `applist` name list, four 1.8 MB app slots `ota_0`..`ota_3`. `nvs` and `phy_init` stay where every Passport app expects them |
| `bootloader_components/main/bootloader_start.c` | Overrides the second-stage bootloader: a power-on, brown-out or power glitch boots the menu; every other reset boots the app `otadata` points at |
| `main/main.c` | Reads the slots and their names, draws the menu, and on OK calls `esp_ota_set_boot_partition()` and restarts |
| `main/applist.c` | Parses the `applist` partition (`ota_1 pixel-aquarium Pixel Aquarium` per line), unit-tested on the host (`tests/test_applist.c`) |
| `main/gfx.c` | Portrait strip renderer with two DMA buffers and a 5x7 font (as in Dino Hop) |

The power button cuts the Passport's power in hardware, so no app can tell it was
pressed. The reset reason the bootloader sees can: it is "power on" only after a
real power cut. The menu picks an app by writing `otadata`, the same thing an OTA
update does. The app then runs from its slot like any IDF app; nothing in the app
has to know about the menu.

Apps need no changes to run in a slot, as long as they use the standard partition
offsets for `nvs` (0x9000) and `phy_init` (0xf000) and fit in 1.8 MB (1856 KB).
An app that needs a bigger flash area, or partitions of its own (SPIFFS, models),
will not fit this layout.

The menu's names come from `applist`, which the `passport` tool writes. A slot
with no name there shows the app's project name instead ("dino-hop" becomes
DINO HOP).

## Build and install

ESP-IDF v5.5.3, ESP32-C3:

```bash
passport install launcher
# or by hand: idf.py build && idf.py -p /dev/cu.usbmodem101 flash
```

Flashing the menu writes the bootloader, partition table, `otadata` and the menu,
and leaves `nvs` (saved app data) alone. The first time, it replaces the single
app that was on the Passport; install that app again into a slot.

Measured on the device: the menu image is about 266 KB, and it is on screen
about 0.25 s after the bootloader starts.
