# THE WEREWOLF — a Zombi SS performance synth

<p align="center">
  <img src="../../extras/werewolf_tools/screens/00_splash.png" width="32%">
  <img src="../../extras/werewolf_tools/screens/01_bootcard.png" width="32%">
  <img src="../../extras/werewolf_tools/screens/02_home.png" width="32%">
</p>

A two-part polyphonic synthesizer for the **ESP32-S3**, built on ESP32Synth, with a 3.2" touch screen,
16 pots, 16 buttons, 5-pin MIDI, a 32-bit PCM5100A DAC, and a Bluetooth web/mobile remote.
It's designed for playing live: the important controls are on fixed knobs, every tab has its own neon
colour so you can see where you are on a dark stage, and the performance buttons (stutter, dub throw,
howl riser, reverb freeze) are in reach without menus.

> The screenshots are rendered from the firmware's own UI code (see *Developer tools*), not mock-ups.

---

## 1. What it does

| | |
|---|---|
| **Voices** | 8 (configurable), shared by **Part A** and **Part B**; modes POLY / MONO / LEGATO, unison ×1–4 with detune + stereo spread, glide, analog drift, chord memory (13 shapes) |
| **Oscillators** | 2 × anti-aliased (PolyBLEP) SAW / PULSE-PWM / TRI / SINE, sub-octave square, noise, **poly-mod** (OSC2 or filter-env → OSC1 pitch, PW or cutoff at audio rate) |
| **Filter** | per-voice, zero-delay-feedback: **LADDER 24 dB** (tanh saturation), **MS-20 style** (clipped resonance, screams at max), LP12, BP12, HP12, drive, key-track, velocity, bipolar envelope |
| **Envelopes** | analog-style exponential AMP + FILTER ADSR (1 ms – 10 s), draggable on screen |
| **Modulation** | LFO1 per voice (6 waves, tempo sync, key retrig, fade-in) · LFO2 per part · mod wheel + aftertouch with selectable destinations |
| **Part FX** | COLOR (tube drive / fuzz / bitcrush) → MOD (chorus / flanger / phaser) → DELAY (ping-pong, tempo-synced, up to 1.5 s) → 2-band EQ → reverb send |
| **Master** | 8-line FDN reverb (lush, modulated, freeze), glue compressor, tape/tube saturator, DC blocker, limiter |
| **Performance** | STUTTER (tempo beat-repeat), THROW (dub delay throw), HOWL (rising resonant sweep), FREEZE (infinite reverb), PANIC |
| **Sequencing** | arpeggiator per part (UP/DOWN/UP-DN/RANDOM/ORDER/CHORD, 1–4 oct, gate, latch, swing) · 16-step sequencer per part (note, velocity, gate/tie, probability, accent, 303-style slide, transpose, step/live record) |
| **Clock** | internal 40–240 BPM, tap tempo, MIDI clock in/out, start/stop |
| **Keyboard** | FOLLOW (plays the selected part), LAYER (A+B) or SPLIT (B below the split point) |
| **Storage** | 64 patch slots, 16 patterns, session auto-restore, 23 factory sounds |
| **Control** | 16 pots (soft takeover), 16 buttons with SHIFT layer, resistive touch, DIN MIDI, BLE-MIDI, optional USB-MIDI, Bluetooth app |
| **Audio** | 48 kHz, 32-bit I2S, true stereo, ~8 ms latency |

## 2. Parts

| Part | Notes |
|---|---|
| ESP32-S3-DevKitC-1 | **Get one with PSRAM (N8R8 / N16R8).** It runs without PSRAM but delays, stutter and graphics get smaller. |
| 3.2" ILI9341 SPI module (red PCB, 14 + 4 pins) | Touch is **XPT2046 resistive**, so single touch only, and it needs a little pressure. A stylus helps. |
| WeAct "I2S Earphone Module" (PCM5100A + HP amp) | Line or headphone out (32 Ω, 160 mW). |
| Arduino-style MIDI shield (6N138, IN/OUT/THRU) | See the 3.3 V warning below. |
| 2 × CD74HC4067 16-channel mux boards | One reads the pots, one reads the buttons. |
| 16 × 10 kΩ linear pots, 16 × momentary switches | |
| Optional: micro-SD card in the display's slot | Not needed for normal use; patches live in internal flash. |

## 3. Wiring

All pins are in `ww_config.h`, so change them there if your wiring differs.

### Audio — WeAct PCM5100A
| Module | ESP32-S3 | |
|---|---|---|
| VCC | 3V3 | |
| GND | GND | |
| BCK | **GPIO 5** | |
| WS | **GPIO 6** | |
| DIN | **GPIO 7** | |
| MC | leave floating | confirmed working on the WeAct board: the PCM5100A derives its clocks from BCK |
| SD | leave floating | confirmed working. Optional: wire it to GPIO 4 and set `PIN_DAC_MUTE 4` so it's held low at boot (no power-on pop) |

### Display — 3.2" ILI9341 + XPT2046 (one shared SPI bus)
| Module | ESP32-S3 | | Module | ESP32-S3 |
|---|---|---|---|---|
| VCC | 3V3 (5V if your board has a regulator jumper set for 5V) | | SCK | **GPIO 12** |
| GND | GND | | SDI (MOSI) | **GPIO 11** |
| CS | **GPIO 10** | | SDO (MISO) | **GPIO 13** |
| RESET | **GPIO 14** | | LED | **GPIO 8** (PWM dimming) |
| DC | **GPIO 9** | | T_CLK / T_DIN / T_DO | same as SCK / SDI / SDO (12 / 11 / 13) |
| T_CS | **GPIO 15** | | T_IRQ | not connected |
| SD_SCK / SD_MOSI / SD_MISO / SD_CS | 47 / 21 / 16 / 3 (optional) | | | |

If colours look inverted, set `TFT_INVERT true`. If red and blue are swapped, set `TFT_RGB_ORDER true`.
If you see glitches, lower `TFT_SPI_HZ` to 27 MHz.

### MIDI shield
| Shield | ESP32-S3 |
|---|---|
| RX (D0) — from the 6N138 | **GPIO 18** |
| TX (D1) — to MIDI OUT | **GPIO 17** |
| 5V | **3V3** (see below) |
| GND | GND |

> **⚠ 3.3 V warning.** The ESP32-S3 pins are **not 5 V tolerant**. Most Arduino MIDI shields pull the 6N138
> output up to their 5 V pin, so powering the shield from 5 V puts 5 V on GPIO 18. Either
> **(a)** power the shield's 5V pin from **3V3**. The 6N138 is specified at 5 V but in practice works at 3.3 V
> on MIDI IN, and MIDI OUT runs at reduced current, which most gear accepts. Or
> **(b)** keep 5 V and put a divider on RX (2.2 kΩ series + 3.3 kΩ to GND).
> **Measure GPIO 18 with a meter before connecting it.** The shield's RX ON/OFF switch must be **ON**.

### Pots and buttons — two CD74HC4067
Both muxes share the address lines and run from **3V3** (never 5 V, because the ADC tops out at about 3.1 V):

| Mux pin | Pot mux | Button mux |
|---|---|---|
| S0 / S1 / S2 / S3 | GPIO 42 / 41 / 40 / 39 | same wires |
| SIG | **GPIO 1** (ADC) | **GPIO 2** |
| EN | GND | GND |
| VCC / GND | 3V3 / GND | 3V3 / GND |
| C0 … C15 | pot wipers (pot ends to 3V3 and GND) | one side of each button (other side to GND) |

Add a 100 nF capacitor from the pot mux SIG pin to GND if readings are jumpy.
If a pot works backwards, swap its outer legs, or set `POT_INVERT` in `ww_io.cpp`.

## 4. The panel

```
   POTS                                                   BUTTONS (C0..C15)
 ┌──────────┬──────────┬──────────┬──────────┐        ┌────────┬────────┬────────┬────────┐
 │ C0 CUTOFF│ C1 RESO  │ C2 F.ENV │ C3 DRIVE │        │ SHIFT  │ PART   │ PAGE   │ HOME   │
 ├──────────┼──────────┼──────────┼──────────┤        ├────────┼────────┼────────┼────────┤
 │ C4 ATTACK│ C5 DECAY │ C6 SUST  │ C7 REL   │        │ PATCH- │ PATCH+ │ OCT -  │ OCT +  │
 ├──────────┼──────────┼──────────┼──────────┤        ├────────┼────────┼────────┼────────┤
 │ C8 LFO RT│ C9 LFO AM│ C10 SPACE│ C11 VOL  │        │ PLAY   │ ARP    │ TAP    │ EG SEL │
 ├──────────┼──────────┼──────────┼──────────┤        ├────────┼────────┼────────┼────────┤
 │ C12 Q1   │ C13 Q2   │ C14 Q3   │ C15 Q4   │ ← under│STUTTER │ THROW  │ HOWL   │ FREEZE │
 └──────────┴──────────┴──────────┴──────────┘  screen└────────┴────────┴────────┴────────┘
```

* **Fixed pots** always do the same job on the selected part. The ADSR row edits the AMP envelope, or the
  FILTER envelope after you press **EG SEL** (the screen shows `EG:F`).
* **Q1–Q4** follow the highlighted row of cells on screen (tap a row to move them). On HOME they are four
  **macros**: hold a macro cell to assign any parameter to it.
* **Soft takeover** (SYSTEM › TAKEOVR = PICKUP): after a page or patch change a pot does nothing until it
  passes the stored value. An amber ▼ on the cell shows where the pot physically is, and the header says
  which way to turn (`>>` / `<<`). Set it to JUMP if you prefer.
* **SPACE** scales the patch's delay and reverb sends: centre = as programmed, 0 = dry, full = double.

| Button | Press | SHIFT + press |
|---|---|---|
| PART | switch the edited part A ↔ B | keyboard mode FOLLOW / LAYER / SPLIT |
| PAGE | next sub-page (OSC ↔ VOICE …) | next tab |
| HOME | HOME page (hold: patch browser) | **quick save** to the patch's slot |
| PATCH − / + | previous / next patch | jump 8 slots |
| OCT − / + | octave shift (live) | sequencer transpose ±1 semitone |
| PLAY | transport start / stop | sequencer **record** |
| ARP | arpeggiator on / off | **latch** |
| TAP | tap tempo | sequencer on / off for this part |
| EG SEL | ADSR pots → AMP / FILTER envelope | SYSTEM page |
| STUTTER / THROW / HOWL / FREEZE | momentary performance FX (hold) | SHIFT + FREEZE = **PANIC** |

## 5. Arduino IDE setup

1. Install the **ESP32 core 3.3.x** (Boards Manager → "esp32" by Espressif).
2. Install **LovyanGFX** (Library Manager, ≥ 1.1.12).
3. Install this repository as a library (it already is if you cloned it into `Documents/Arduino/libraries/ESP32Synth`).
   Then open **File › Examples › ESP32Synth › TheWerewolf**, and *Save As* into your sketchbook so you can edit pins.
4. Tools menu:

| Setting | Value |
|---|---|
| Board | ESP32S3 Dev Module |
| CPU Frequency | 240 MHz |
| Flash Size | your board's (8 MB / 16 MB) |
| PSRAM | **OPI PSRAM** for N8R8 / N16R8, QSPI for N8R2 |
| Partition Scheme | **Huge APP (3MB No OTA/1MB SPIFFS)** |
| USB CDC On Boot | Enabled (optional, gives Serial over the USB port) |

`build_opt.h` sits next to the sketch. The ESP32 core passes it to **every** file it compiles, including the
ESP32Synth library, which sets 128-sample audio blocks × 3 DMA buffers (about 8 ms) instead of the library's
default 512 × 6 (about 64 ms). It also lowers the library's minimum delay buffer, so boards without PSRAM keep
enough internal RAM for Bluetooth. If you copy the sketch, keep that file with it. The boot screen shows
`LATENCY … LAGGY` if it didn't take effect.

**First boot** writes the factory bank, then asks you to tap the four touch-calibration arrows.
To recalibrate later, go to SYSTEM › CALIBRATE.

## 6. Playing it

* **HOME**: big striped patch name, part A/B boxes with live voice "fangs" and ARP / LATCH / SEQ / OCT state,
  an oscilloscope, BPM, beat lights, output meters, and the four macros.
  Tap a part box to select that part, or tap the name to open the patch browser.
* **OSC / FILT / ENV / MOD / FX** are parameter pages. Tap a cell to focus its row on Q1–Q4, drag up or down
  to change it, tap to cycle choices, and double-tap to reset to default. On FILT, drag on the response
  curve (X = cutoff, Y = resonance). On ENV, drag the envelope nodes directly.
* **SEQ › ARP** has the arp settings. **SEQ › STEP SEQ** has a 16-step grid: tap to select a step,
  double-tap to toggle a rest, and use Q1–Q4 for NOTE / VELO / GATE / PROB. The buttons set ACC, SLIDE, TIE,
  CLEAR, LEN and DIV, plus pattern load/save and transpose.
  To record: SHIFT+PLAY arms record. With the transport stopped, each note you play fills the next step;
  while playing, notes are quantised into the running pattern.
* **PLAY › XY PAD**: drag to sweep two parameters, which spring back when you let go (toggleable).
  Tap X or Y to reassign. Q1/Q2 move the dot too.
* **PLAY › KEYS**: 16 scale-locked pads (scale and root are set in SYSTEM). **HOLD** latches pads, so you can
  build chords even though the touch screen is single-touch.
* **Layer / split**: SHIFT+PART cycles the keyboard mode. In SPLIT, part B plays below the split note
  (SYSTEM › SPLIT).
* A typical live setup: B = bass running the step sequencer, A = pad or lead played by hand or the arpeggiator,
  macros on detune / glide / delay feedback / chorus, and your hand near HOWL and THROW.

On a fresh boot, **press PLAY**: part B runs a demo acid bass line under the MIDNIGHT pad on part A.

### Factory sounds
MIDNIGHT · FULL MOON · MOONRISE · GHOST CHOIR · ECLIPSE STR · PULSE CHASER · WOLF PACK (4× unison) ·
SILVER BULLT · CRYPT KEYS · BLOOD ORGAN · HOLLOW BELL · FANG STAB (chord memory) · BONE PLUCK · TAPE DREAM ·
HOWL LEAD · GRAVE BRASS · WEREWOLF (wobble growl) · STATIC SWARM · LYCAN BASS · SUB HUNTER · ACID MOON ·
OUTRUN BASS (octave arp) · NIGHT STALKR (arp). Edit them in `ww_presets.h`.

## 7. MIDI

* **Channel A** (default 1) is the keyboard channel, routed by KB MODE. **Channel B** (default 2) plays part B directly.
* Notes, velocity, pitch bend (range per patch), mod wheel, channel aftertouch, sustain pedal,
  program change (loads that slot into the part), clock / start / stop / continue.
* **MIDI OUT** sends notes generated by the arp, sequencer, on-screen keys and the app (not your input
  notes, to avoid loops), plus 24-ppqn clock and start/stop while CLOCK = INT. The shield's THRU jack is hardware.
* **BLE-MIDI**: the synth advertises as a standard Bluetooth MIDI device, so iPad (GarageBand, AUM), macOS and
  Windows MIDI apps can play it without wires.
* **USB-MIDI** (optional): set `WW_USB_MIDI 1`, choose *Tools › USB Mode: USB-OTG (TinyUSB)*, and upload through the "UART" port.

**CC map** (on the part's channel):

| CC | Parameter | CC | Parameter |
|---:|---|---:|---|
| 1 | MOD WHEEL (dest per patch) | 71 | RESONANCE |
| 5 | GLIDE | 72 | AMP RELEASE |
| 7 | PART LEVEL | 73 | AMP ATTACK |
| 10 | PART PAN | 74 | CUTOFF |
| 14 | OSC1 PULSE WIDTH | 75 | AMP DECAY |
| 15 | OSC1 LEVEL | 76 | LFO1 RATE |
| 16 | OSC2 FINE | 77 | LFO1 DEPTH |
| 17 | OSC2 LEVEL | 78 | LFO1 FADE IN |
| 18 | SUB OSC LEVEL | 79 | AMP SUSTAIN |
| 19 | NOISE LEVEL | 85 | COLOR AMOUNT |
| 20 | POLY MOD AMOUNT | 86 | COLOR TONE |
| 21 | FILTER DRIVE | 87 | MOD FX RATE |
| 22 | FILTER ENV AMT | 88 | MOD FX DEPTH |
| 23 | KEY TRACK | 89 | DELAY TIME |
| 24 | VELO > FILTER | 90 | DELAY FEEDBACK |
| 25 | FILTER ATTACK | 91 | REVERB SEND |
| 26 | FILTER DECAY | 92 | DELAY MIX |
| 27 | FILTER SUSTAIN | 93 | MOD FX MIX |
| 28 | FILTER RELEASE | 94 | UNISON DETUNE |
| 29 | LFO2 RATE | 95 | SPACE (FX MACRO) |
| 30 | LFO2 DEPTH | 120 | ALL SOUND OFF |
| 64 | SUSTAIN PEDAL | 123 | ALL NOTES OFF |

## 8. The Bluetooth app

`docs/werewolf/index.html` is a single file with no external dependencies. It covers every parameter,
the patch browser and save, transport, arp and latch, perf FX, a **two-finger XY pad**, a **multi-touch
keyboard** with bend and mod strips (chords on a phone, which the resistive screen can't do), and a
sequencer editor. Changes sync both ways: turn a pot and the app follows.

* **Hosting**: in the GitHub repo go to *Settings › Pages › Deploy from a branch*, pick this branch and `/docs`.
  The app is then at `https://<you>.github.io/ESP32Synth/werewolf/`. Opening the file locally in desktop
  Chrome also works.
* **Browsers**: Chrome or Edge on Android, Windows, macOS, Linux and ChromeOS. **iPhone/iPad Safari has no
  Web Bluetooth**: use the Bluefy browser, or play the synth over BLE-MIDI from an iOS music app.
* If you add parameters to the firmware, run `python3 extras/werewolf_tools/gen_webapp_params.py` so the
  app's table matches.

## 9. Sound-engine notes

* Voices are ESP32Synth custom stereo voices. The library handles I2S, voice lifecycle, buses and the
  delay/chorus/drive FX. The Werewolf DSP (`ww_dsp.cpp`, float, using the S3's FPU) does oscillators,
  filters, envelopes, reverb, stutter and master processing.
* Note allocation, the arpeggiator, the sequencer and the clock all run **inside the audio task**, once per
  128-sample block (2.7 ms), so timing doesn't depend on the UI.
* **Saving to flash briefly stalls both CPU cores** on the ESP32. Every save fades the audio out and back in
  (about 60 ms of silence) instead of letting the DAC buzz. Session auto-save only happens when nothing is sounding.

## 10. What has and hasn't been verified

| Verified | How |
|---|---|
| DSP and engine (voices, filters, envelopes, arp, sequencer, stealing, sustain, stutter, howl, freeze, all 23 presets) | compiled natively and rendered to WAV: no NaN, no clipping, no stuck voices, filter levels balanced (`extras/werewolf_hosttest`) |
| **Real ESP32-S3 build** | arduino-cli + **arduino-esp32 3.3.13** + **LovyanGFX 1.3.1**, ESP32S3 Dev Module / OPI PSRAM / Huge APP: **0 warnings** in the Werewolf code with `--warnings all`. Flash 982 KB (31 %), static RAM 101 KB (30 %). Also builds with USB-MIDI (TinyUSB) + RGB LED enabled |
| `build_opt.h` really applies | the verbose build log shows `@build_opt.h` on ESP32Synth's own compile line |
| Audio-task stack | `-fstack-usage`: deepest engine path ≈ 1 KB of the library's 4 KB audio-task stack |
| Bluetooth on core 3.3.x | it uses **NimBLE** on the S3; checked that NimBLE calls the connect / disconnect / write callbacks the firmware uses |
| UI layout | the real UI code rendered on the host with LovyanGFX's own fonts (screenshots above) |
| Web app | runs in headless Chromium at phone size with no console errors |

| **Not** verified yet | Risk |
|---|---|
| Running on hardware | CPU load is an estimate: 8 voices plus all FX should fit in about 60–75 % of the audio core. The header shows CPU%. If it goes over 85 %, lower `WW_VOICES` or use LP12 instead of LADDER on big pads. |
| Touch accuracy, pot noise, MIDI shield at 3.3 V | depends on your parts |

## 11. Troubleshooting

* **No sound**: check BCK/WS/DIN and VCC/GND (MC and SD can float). Serial prints `I2S FAILED` if the driver didn't start.
* **Laggy notes**: the boot log shows `LATENCY … LAGGY` because `build_opt.h` is missing.
* **Clicks or dropouts**: CPU% too high. Reduce voices, unison, or the MS-20/LADDER filters on huge chords.
* **Touch is offset**: SYSTEM › CALIBRATE.
* **Pots jitter**: add the 100 nF cap and keep the pot wiring short. The dead-band is `DEADBAND` in `ww_io.cpp`.
* **"LITTLEFS FAIL"**: wrong partition scheme. Use Huge APP.
* **App can't find the synth**: make sure no other app (for example a DAW using BLE-MIDI) is already connected.

## 12. Developer tools (`extras/`)

| Path | What |
|---|---|
| `extras/werewolf_hosttest/test_main.cpp` | native engine test that renders WAVs (`g++ -O2 -std=gnu++17 -DWW_HOST_TEST …`, see the file header) |
| `extras/werewolf_hosttest/preview/build_preview.sh` | renders every UI page to PNG on a PC |
| `extras/werewolf_tools/make_assets.py` | rebuilds `ww_assets.h` (skull splash, wordmark, katakana) |
| `extras/werewolf_tools/gen_webapp_params.py` | syncs the app's parameter table |

---
*THE WEREWOLF © Zombi SS. Built on ESP32Synth by Danilo Gabriel (MIT). Display driver LovyanGFX (FreeBSD).*
