# Bordcomputer (Beta)

An extended on-board computer for EntryNav2 (EntryEvo, firmware 002.176.001), installed through the [EntryNav2 Store](https://github.com/elsi06/entrynav2_store).

Open **Media/Radio → Bordcomputer**. The iDrive list shows four pages, each with the value it leads with. A drawn panel to the right of the list shows the page you selected:

| Page | Shows |
|---|---|
| Overview | speed gauge, range, average consumption, outside temperature, speed over the last five minutes |
| Energy & charging (electric) / Energy & fuel | battery or tank ring, range, charging state, battery temperature, 12 V battery, consumption over five minutes (recuperation in violet) |
| Trip | distance and time since the app first received values, average speed, G-meter, average consumption, odometer |
| Drive / Engine & surroundings | engine speed or motor torque, coolant and oil or battery temperature, accelerator pedal, outside and inside temperature, altitude, heading |

**Live view** covers the screen with a large speed gauge, the drive values with the G-meter and the energy values. **BACK** returns to the list.

The app decides by itself whether the car is electric (it reports a high-voltage state of charge or electric range) or has a combustion engine, and shows only what the car reports. A value the car does not send shows as "–". It only reads: nothing is ever written to the car.

**Colour world** follows the car. On a MINI the panel wears the iDrive's Lounge colours and turns to its red Go-Kart world in Sport, as the iDrive itself does when its colour world follows the driving mode. On a BMW the colours stay and the live view shows the driving mode in the iDrive's colour for it. The line **Colour world** in the list fixes Lounge or Go-Kart instead; the car's own setting cannot be read by an app. How the mode and the colours were taken from the firmware: [docs/drive-mode-colors.md](docs/drive-mode-colors.md).

**Demo mode** (second-to-last line of the list) shows invented values for an electric car or a combustion car. The header then says DEMO instead of LIVE.

## How it works

- `plugin/menu.cpp` is an iDrive PluginApp (RHMI). It subscribes to the HMI's Car Data Service (CDS) properties, such as `driving.speedActual`, `sensors.SOCBatteryHybrid` or `engine.temperature`, updates the list lines and passes every value on to the panel. It runs inside the HMI, so it never blocks: the panel gets its commands over a non-blocking socket, and a panel that dies is restarted at most every five seconds.
- `panel/` is `bordcomputer-panel`, a small C program. It draws with the car's cairo and its own MINI fonts into shared-memory Wayland buffers on an IVI surface (`0x7eb0c001`). It places that surface above iDrive on layer `0x80000000` with `LayerManagerControl`: only its own entry is added to the layer's render order, every other surface keeps its place, and the screen's layer order is never touched.
- The plugin learns the brand (MINI, BMW, BMW i, M) from the `/opt/hmi/data/ro/<brand>/` files the HMI has mapped or open, since it runs inside the HMI's process, and tells the panel (`brand`, `world`). The panel maps `driving.mode` / `driving.mode35up` with the HMI's own tables.
- The panel and the plugin keep their own copy of the values. The plugin counts the trip from the HMI's start and passes its starting point on (`trip`), so both show the same distance and time.
- The app declares the Store permission `background`: the panel program stays running, idle, while its screen is closed.
- The JSON layout of each CDS property is read generously (`panel/model.c`): known paths first, then a key at the end of any path, then a single number. The first text of every property is written once to `/var/local/data/entry-store-apps/bordcomputer/cds-samples.txt`, so the formats a real car sends can be checked. The panel's log is `panel.log` next to it.

## Build

The files the Store installs are built on a computer, not in GitHub Actions: building needs the ARM toolchain, the libraries a prepared EntryEvo emulator checkout (`../EntryEvo-Emulator`) extracts from the car's firmware, and the pinned PluginApp framework, none of which may be published. `dist/` holds the build of the current version and is committed. The Store action only signs and publishes it.

With the prepared emulator checkout next to this repository:

```sh
python3 build.py        # writes dist/: plugin/ and bin/, as entrynav2-store.json maps them
python3 ../entrynav2_store/hu_store/publisher.py validate --root . --repository elsi06/entrynav2-bordcomputer --version 0.1.0
```

Rebuild `dist/` and commit it with every change to `panel/` or `plugin/`.

Design preview on a Mac or Linux PC with cairo and FreeType installed. It draws every page with demo values over an iDrive screenshot. The fonts are the car's own: copy `MINI_TA_RG.ttf` and `MINI_TA_HD.ttf` from the firmware into `fonts-local/` (ignored by Git, never commit them).

```sh
mkdir -p build && cc -std=gnu11 -O2 -o build/preview panel/preview.c panel/draw.c panel/model.c panel/text.c \
   $(pkg-config --cflags --libs cairo freetype2) -lm
build/preview fonts-local/MINI_TA_RG.ttf fonts-local/MINI_TA_HD.ttf screenshot.png build/ electric   # or combustion, add en
```

Tests of the pure parts (JSON, CDS mapping, demo trip, number format, layer manager output). CI runs them on every pull request and release:

```sh
mkdir -p build && cc -std=gnu11 -o build/test_panel tools/test_panel.c panel/model.c panel/text.c panel/ilm.c -lm && build/test_panel
```

Emulator check: installs `dist/` into a disposable emulator disk with the demo mode on, opens the app with the emulated controller and takes screenshots of the list, every page, the live view and leaving the app.

```sh
python3 tools/check_emulator.py build/emulator-check
```

## Install

In iDrive: **Apps → Repositories → Add repository**, enter `elsi06/entrynav2-bordcomputer` and compare the publisher key fingerprint with this one:

```text
0CF95BB4C4458631C01B875EA6FC81E1E0A7B9293555EC7BAC7D5DEEAAFA03DC
```
 The HMI loads the plugin at its next start. Read [DISCLAIMER.md](DISCLAIMER.md) first.

## Licence

Starting with 0.1.1, the original code and documentation in this repository are licensed under [PolyForm Noncommercial 1.0.0](LICENSE), as the EntryNav2 Store is. Keep the `Required Notice` line from [LICENSE](LICENSE) with every copy. Commercial use requires separate permission from elsi06. Version 0.1.0 was published under the MIT License and keeps those terms.

The plugin links the PluginApp framework of [EntryNav2 (EntryEvo) Android Auto](https://github.com/Jiraiya43/EntryNav2-Android-Auto), also PolyForm Noncommercial 1.0.0. The built plugin ships that project's licence as `LICENSE.md` with a `NOTICE`.

Bordcomputer is an independent project. It is not affiliated with, authorized or endorsed by BMW AG or MINI. BMW, MINI and iDrive are trademarks of BMW AG.

## Beta: not tested on a car yet

Checked in the emulator and on the PC only. What still needs a car: which CDS properties a MINI actually delivers and in which layout (see `cds-samples.txt`), the units of the consumption values, and the panel's speed on the head unit's CPU.
