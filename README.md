<p align="center"><img src="assets/icon.svg" alt="ESPHome Grid Frequency" width="160"></p>

# ESPHome Grid Frequency

[![Install in the browser](https://img.shields.io/badge/Install%20in%20the%20browser-ESP%20Web%20Tools-1F3A5F?logo=esphome&logoColor=white)](https://baront808.github.io/esphome-grid-frequency/)

**[English](#english) · [Deutsch](#deutsch)**

---

## English

Measures the **mains grid frequency** with an ESP32, ESP32-C3 or ESP32-S3 – **without any connection
to the mains**. A piece of wire on an analog pin picks up the 50 Hz hum that every power cable in the
house radiates. The result appears in Home Assistant as a sensor with about 1 mHz resolution.

Works on its own or together with other ESPHome functions, e.g. a Bluetooth proxy.
It is the local, independent source for the [Grid Frequency Monitor](https://github.com/BaronT808/ha-grid-frequency-monitor) integration.

> ℹ️ **Early version.** Tested on an ESP32 (WROOM-32D, GPIO34), an ESP32-S3 (GPIO1) and an
> ESP32-C3 Super Mini (GPIO3): all agree with public reference sources within 1–3 mHz, and within
> ±0.2 mHz once `calibration_ppm: auto` has learned the crystal error.

### 1. About this project

I am not a programmer. The code and this repository were created by **Claude (Anthropic's AI
assistant)** in conversation with me. I test on my own devices and decide what goes in. I can report
problems and test, but I cannot review the code myself like a developer would.

The idea and the measuring principle come from [GridFrequency](https://github.com/bertrik/GridFrequency)
by **Bertrik Sikken / revspace** – see section 8.

### 2. What you need

| Part | Notes |
|---|---|
| ESP32, ESP32-C3 or ESP32-S3 | e.g. Luatos CORE-ESP32-C3, ESP32-C3 Super Mini (see `examples/grid-frequency-esp32c3-supermini.yaml`) or any ESP32 DevKit |
| About 20 cm insulated wire | e.g. a Dupont jumper wire; thickness does not matter |
| USB power supply | a normal phone charger **in a wall socket** – not a power bank (see below) |
| ESPHome | e.g. the ESPHome Device Builder app in Home Assistant |

#### Supported chips

The measurement needs an ADC that samples one pin **continuously by DMA** at a rate taken from the
crystal. Chips without that cannot measure with the wire antenna.

| Chip | Status | ADC pins | Notes |
|---|---|---|---|
| ESP32 | ✅ tested | GPIO32 – GPIO39 | also together with a Bluetooth proxy |
| ESP32-S3 | ✅ tested | GPIO1 – GPIO10 | |
| ESP32-C3 | ✅ tested | GPIO0 – GPIO4 | incl. ESP32-C3 Super Mini |
| ESP32-S2 | 🧪 experimental | GPIO1 – GPIO10 | compiles, not tested on hardware |
| ESP32-C5 | 🧪 experimental | GPIO1 – GPIO6 | compiles, not tested on hardware |
| ESP32-C6 | 🧪 experimental | GPIO0 – GPIO6 | compiles, not tested on hardware |
| ESP32-C61 | 🧪 experimental | GPIO1, 3, 4, 5 | compiles, not tested on hardware |
| ESP32-H2 | 🧪 experimental | GPIO1 – GPIO5 | no Wi-Fi: needs Thread (border router) |
| ESP32-P4 | 🧪 experimental | GPIO16 – GPIO23 | no Wi-Fi of its own: Ethernet or a Wi-Fi co-processor |
| RP2040 / RP2350 (Pico W, Pico 2 W) | 🧪 experimental | GPIO26 – GPIO28 | own ADC/DMA code; no web installer, flash the `.uf2` |
| ESP32-C2 | ❌ not supported | – | ADC has no DMA |
| ESP8266 | ❌ not supported | – | single ADC without DMA; fast reading breaks Wi-Fi |
| BK72xx, RTL87xx, LN882x (LibreTiny) | ❌ not supported | – | only slow single readings |
| nRF52 | ❌ not supported | – | possible in principle, but Thread only and no SNTP |

🧪 **Experimental** means: it compiles and uses the same measuring method, but nobody has tested it
on real hardware yet. ESPHome prints a warning for these chips. Please open an issue and tell how it
works.

### 3. Wiring

**Only the antenna – nothing else.**

| Chip | Recommended pin | Other ADC1 pins |
|---|---|---|
| ESP32-C3 | GPIO3 | GPIO0, 1, 2, 4 |
| ESP32 | GPIO34 | GPIO32, 33, 35, 36, 37, 38, 39 |
| ESP32-S3 | GPIO1 | GPIO2 – GPIO10 |

- Plug the wire onto the pin, leave the other end **free**. It must not touch anything.
- Put the ESP near a socket or power cable and lay the wire a few centimetres next to the cable.
  Do not wrap it around and never connect it to the mains.
- Only ADC1 pins work, because ADC2 is blocked while Wi-Fi is on. Pins for the experimental chips:
  see "Supported chips" above.

> ⚠️ **Power the ESP from a USB charger in a wall socket – not from a power bank** or a laptop on
> battery. The antenna measures against the mains, and the charger provides that reference. Many
> power banks also switch off on their own because an ESP draws so little current, so the ESP keeps
> restarting.

### 4. Configuration

There are two ways:

**A – Ready-made firmware from the browser (no YAML needed)**

[![Install in the browser](https://img.shields.io/badge/Install%20in%20the%20browser-ESP%20Web%20Tools-1F3A5F?logo=esphome&logoColor=white)](https://baront808.github.io/esphome-grid-frequency/)

1. Open the [web installer](https://baront808.github.io/esphome-grid-frequency/) in Chrome or Edge on a computer.
2. Connect the ESP via USB, click **Connect** and then **Install**. The right firmware for your chip is chosen
   automatically (antenna on the recommended pin from section 3).
3. Enter your Wi-Fi. Home Assistant finds the device by itself.
4. Optional: in the ESPHome Device Builder click **Take control** on the discovered device. You get the full
   configuration (the files in [`firmware`](firmware)) and can change the pin, the calibration or add more.

**B – The component in your own configuration**, e.g. next to a Bluetooth proxy:

```yaml
external_components:
  - source: github://BaronT808/esphome-grid-frequency@main
    components: [grid_frequency]

time:
  - platform: sntp

sensor:
  - platform: grid_frequency
    pin: GPIO3
    update_interval: 3s
    calibration_ppm: auto
    frequency:
      name: "Grid frequency"
    signal_level:
      name: "Grid frequency signal level"
    quality:
      name: "Grid frequency signal quality"
```

With `@main` you get the latest version every time you install. To stay on a fixed version instead, use the
number of a [release](https://github.com/BaronT808/esphome-grid-frequency/releases), e.g. `@v0.2.0`.

Complete examples for every chip and one with a Bluetooth proxy are in the folder [`examples`](examples).

| Option | Default | What it does |
|---|---|---|
| `pin` | – | ADC1 pin with the antenna |
| `update_interval` | `3s` | Measuring window. Longer = steadier value and fewer database entries. With a weak signal use `5s` or `10s`. |
| `calibration_ppm` | `auto` with sntp, else `0` | Correction for the crystal of your board: `auto` learns it from network time, or a fixed value in ppm (section 6) |
| `nominal_frequency` | `50` | `60` for 60 Hz grids |
| `min_signal_level` | `1` | Below this signal level (%) no frequency is published |
| `min_quality` | `30` | Below this signal quality (%) no frequency is published ("unknown" instead of a wrong value) |
| `max_jump` | `0.05` | Jump filter in Hz. A value that jumps further than this is held back for one update and only published if the next value confirms it. `0` turns the filter off. |
| `sample_rate` | `20000` | ADC sample rate in Hz (normally leave it) |

#### Optional: ESPHome optimisation hints

When the ESP starts, ESPHome may show yellow warnings such as `Set flash_chip: …`,
`Set minimum_chip_revision: …` or `Set sram1_as_iram: true`. They do not affect the measurement.
They are tips for smaller firmware and more IRAM (fast memory), which helps most together with a
Bluetooth proxy. The values were detected on **your** chip, so take them from **your own log** and
add them to **your** YAML (not to the component, they differ from board to board):

```yaml
esp32:
  framework:
    type: esp-idf
    advanced:
      flash_chip: generic          # value from your log
      minimum_chip_revision: "3.1" # value from your log (ESP32 only)
      sram1_as_iram: true          # only if your log suggests it (ESP32 only)
```

A wrong value can stop the ESP from starting. If its bootloader supports rollback (shown in the log
under Safe Mode), it returns to the previous firmware by itself; otherwise flash it again via USB.
Change one device first and check that it starts normally.

### 5. Sensors and finding a good spot

| Sensor | Meaning |
|---|---|
| Frequency | Grid frequency in Hz. Published after a warm-up of about one minute. |
| Signal level | Strength of the 50 Hz signal in % of the ADC range. Move the wire until this is as high as possible. |
| Signal quality | Share of the signal that really is the grid tone. Above 50 % is good. |

Optional diagnostic sensors (add them like `quality`, e.g. `adc_restarts: { name: "ADC restarts" }`):

| Sensor | Meaning |
|---|---|
| `adc_restarts` | How often the watchdog restarted the ADC since boot (no samples for 0.5 s) |
| `buffer_overflows` | How often samples were lost since boot; the measurement starts over each time |
| `rejected_outliers` | Values the jump filter (`max_jump`) threw away since boot |
| `measured_sample_rate` | ADC sample rate measured against the ESP timer, in Hz |
| `calibration` | Calibration in use, in ppm (fixed or learned with `calibration_ppm: auto`) |

Optional grid sensors:

| Sensor | Meaning |
|---|---|
| `grid_time_deviation` | How far a clock driven by the grid is ahead (+) or behind (−) of real time, in s. It adds up the frequency deviation and is stored every 10 minutes and before every planned restart (update), so it carries on after a restart. Time without measurement (gaps over 30 s, restarts, power cuts) counts as exactly 50 Hz. |
| `rocof` | Rate of change of frequency between two consecutive values, in mHz/s. Normal operation stays within a few mHz/s; large disturbances reach 100 mHz/s and more. |

The grid time deviation is only as good as the calibration: an error of 1 ppm (0.05 mHz) adds about 0.09 s per day. With `calibration_ppm: auto` it is good for trends over hours and days, not as an exact copy of the official value.

To start the grid time over at 0, add a button:

```yaml
button:
  - platform: grid_frequency
    name: "Reset grid time"
```

### 6. Accuracy and calibration

- The measurement follows the crystal of the ESP. Its tolerance is a few ppm; 20 ppm would mean
  1 mHz offset. This is a **fixed offset**, the changes of the grid frequency are measured correctly anyway.
- The offset comes from the crystal on **your** board, not from the chip type. Every board needs its own
  value; two boards of the same model can easily differ by 10 ppm or more.

#### Automatic: `calibration_ppm: auto`

The ESP can learn the error of its crystal by itself. The ADC and the ESP timer run from the same crystal.
The ESP compares its timer with network time (SNTP) at every time sync. Over many hours the difference shows
how fast or slow the crystal runs. A single sync is off by a few milliseconds, but over 24 hours that is only
a few hundredths of a ppm.

```yaml
time:
  - platform: sntp          # required; the Home Assistant time source is too coarse

sensor:
  - platform: grid_frequency
    pin: GPIO34
    calibration_ppm: auto
    calibration:            # optional: shows the value in use
      name: "Grid frequency calibration"
```

- **Default:** If your configuration has `time: - platform: sntp`, `auto` is used even without the
  `calibration_ppm` line. Without sntp the default is `0`. The ready-made firmware from the web installer uses
  `auto`. In our test the ESP32 learned +22.6 to +23.2 ppm after about 10 hours (measured by hand: +23 ppm).
- **Learning time:** about 6 to 24 hours, depending on the network. Until then the ESP uses `0`, or the value
  it learned before the last restart. In the log it says `still learning` until the value is ready.
- The learned value is **stored** and survives restarts and updates. It is stored again at most every 6 hours
  if it changed by 0.2 ppm or more, to spare the flash.
- It **keeps learning**: older syncs count less and less (time constant 48 hours), so it follows slow changes
  with temperature and ageing.
- If someone sets the clock (a jump of more than 10 s), learning starts over.
- It does not use a grid reference. The measurement stays independent, which is the point when you compare
  it with other sources.

#### Comparison with the reference

On 7 Dec 2026 the grid frequency was unusually low in the afternoon (down to 49.891 Hz). Two boards
(ESP32 with `auto`, ESP32-S3 with a fixed 31 ppm) were compared with the
[Grid Frequency Monitor](https://github.com/BaronT808/ha-grid-frequency-monitor) integration (Energy-Charts):

![ESP32 and ESP32-S3 compared with the reference](assets/comparison-2026-12-07-en.png)

- 1-minute average: at most 6 mHz difference from the reference, on average 0.0 mHz.
- The two ESPs differ from each other by about 1 mHz.
- The reference is about 7 s behind the ESPs (delay of the online source).

#### Step by step: finding `calibration_ppm` yourself

If you do not want to use `auto` (e.g. no internet access) or want to check it, you can measure it yourself.

You need a reference in Home Assistant, e.g. the frequency sensor of the
[Grid Frequency Monitor](https://github.com/BaronT808/ha-grid-frequency-monitor) integration.

1. **Let it run.** Leave the ESP running for at least 6 hours, ideally overnight, without restarts or
   firmware updates. Skip the first hour after a restart, the measured sample rate is still settling then.
2. **Average both.** In Home Assistant create two helpers of the type *Statistics*
   (Settings → Devices & services → Helpers → Create helper → Statistics):
   one for the ESP frequency, one for the reference. Characteristic *Mean*, max age `8:00:00`,
   sampling size `20000` (enough for 8 hours at 3 s). Wait until they cover the whole window.
3. **Calculate.** Read both means and take the difference in mHz:
   `Δ = ESP mean − reference mean` (in Hz × 1000).
   Then `calibration_ppm = −Δ ÷ 0.05` (for 60 Hz grids: `−Δ ÷ 0.06`).
   If `calibration_ppm` is already set, **add** the result to the current value.
4. **Enter and check.** Put the value into your YAML, install, and compare again for one night. The mean
   difference should now be within about ±0.2 mHz.

Example: over one night the ESP32 showed on average 1.16 mHz less than the reference.
`−(−1.16) ÷ 0.05 = +23.2` → `calibration_ppm: 23`. A second board measured −1.57 mHz → `calibration_ppm: 31`.

Tips: the value drifts a few ppm with temperature and ageing, so check it about once a year. Single
values of the reference can lag a few seconds; that averages out over hours.
- Simulated results: clean signal < 0.01 mHz error, with strong harmonics < 0.3 mHz, very weak signal
  with a 10 s window < 2 mHz. Real values depend on the antenna and the electrical noise around it.

### 7. Troubleshooting

| What you see | Meaning |
|---|---|
| Frequency "unknown" in the first minute | Normal: the sample rate is measured first. |
| Frequency stays "unknown" | Signal level below `min_signal_level` or quality below `min_quality`. Move the wire closer to a power cable. |
| Signal level jumps around, device keeps disconnecting | Usually a power bank. Use a USB charger in a wall socket (section 3). |
| `No ADC data … restarting the ADC` in the log | The ADC stopped delivering samples (seen on the ESP32-S3). The component restarts it by itself; the frequency is back after about one minute. |
| `Jump to … held back` in the log | The jump filter is checking an unusual value. Normal now and then; if it happens constantly, the signal is poor. |
| Value jumps by several mHz | Weak signal. Increase `update_interval` to `5s` or `10s`. |
| `ADC buffer overflow` in the log | The ESP was too busy to read the samples. The measurement restarts by itself. If it happens often, increase `update_interval` or remove other heavy components. |
| `GPIO… is not an ADC1 pin` | Choose a pin from the table in section 3. |

### 8. Credits and license

- The idea and the measuring principle (wire antenna, phase method) come from
  **[GridFrequency](https://github.com/bertrik/GridFrequency) by Bertrik Sikken / revspace**
  (MIT license). Many thanks! This component is an independent implementation for ESPHome; no code
  was copied from that project.

The license in plain words:

Copyright (C) 2026 BaronT808

- This project is under the **[GNU General Public License v3.0](LICENSE)** (GPL-3.0).
- **You may** use it for free, change it and share it – privately and commercially.
- **You must**, if you pass it on: publish the complete source code under the GPL-3.0 as well, keep the
  copyright notice and say what you changed.
- **Not possible:** turning it, or a version based on it, into a closed product.
- There is no warranty.

---

## Deutsch

Misst die **Netzfrequenz** mit einem ESP32, ESP32-C3 oder ESP32-S3 – **ohne jede Verbindung zum
Stromnetz**. Ein Stück Draht an einem Analog-Pin fängt das 50-Hz-Brummen auf, das jede Stromleitung
im Haus abstrahlt. Das Ergebnis erscheint in Home Assistant als Sensor mit etwa 1 mHz Auflösung.

Läuft allein oder zusammen mit anderen ESPHome-Funktionen, z. B. einem Bluetooth-Proxy.
Es ist die lokale, unabhängige Quelle für die Integration [Grid Frequency Monitor](https://github.com/BaronT808/ha-grid-frequency-monitor).

> ℹ️ **Frühe Version.** Getestet auf einem ESP32 (WROOM-32D, GPIO34), einem ESP32-S3 (GPIO1) und
> einem ESP32-C3 Super Mini (GPIO3): Alle stimmen auf 1–3 mHz mit öffentlichen Referenzquellen überein,
> nach dem Lernen von `calibration_ppm: auto` auf ±0,2 mHz.

### 1. Über dieses Projekt

Ich bin kein Programmierer. Der Code und dieses Repository wurden von **Claude (KI-Assistent von
Anthropic)** im Gespräch mit mir erstellt. Ich teste auf meinen eigenen Geräten und entscheide, was
reinkommt. Ich kann Fehler melden und testen, den Code selbst aber nicht wie ein Entwickler prüfen.

Idee und Messprinzip stammen von [GridFrequency](https://github.com/bertrik/GridFrequency)
von **Bertrik Sikken / revspace** – siehe Abschnitt 8.

### 2. Was du brauchst

| Teil | Hinweis |
|---|---|
| ESP32, ESP32-C3 oder ESP32-S3 | z. B. Luatos CORE-ESP32-C3, ESP32-C3 Super Mini (siehe `examples/grid-frequency-esp32c3-supermini.yaml`) oder ein beliebiges ESP32-DevKit |
| Etwa 20 cm isolierter Draht | z. B. ein Dupont-Steckkabel; die Dicke ist egal |
| USB-Netzteil | ein normales Handy-Ladegerät **in der Steckdose** – keine Powerbank (siehe unten) |
| ESPHome | z. B. die App ESPHome Device Builder in Home Assistant |

#### Unterstützte Chips

Die Messung braucht einen ADC, der einen Pin **ohne Pause per DMA** abtastet, im Takt des Quarzes.
Chips ohne diese Funktion können mit der Drahtantenne nicht messen.

| Chip | Status | ADC-Pins | Hinweis |
|---|---|---|---|
| ESP32 | ✅ getestet | GPIO32 – GPIO39 | auch zusammen mit Bluetooth-Proxy |
| ESP32-S3 | ✅ getestet | GPIO1 – GPIO10 | |
| ESP32-C3 | ✅ getestet | GPIO0 – GPIO4 | inkl. ESP32-C3 Super Mini |
| ESP32-S2 | 🧪 experimentell | GPIO1 – GPIO10 | kompiliert, nicht auf Hardware getestet |
| ESP32-C5 | 🧪 experimentell | GPIO1 – GPIO6 | kompiliert, nicht auf Hardware getestet |
| ESP32-C6 | 🧪 experimentell | GPIO0 – GPIO6 | kompiliert, nicht auf Hardware getestet |
| ESP32-C61 | 🧪 experimentell | GPIO1, 3, 4, 5 | kompiliert, nicht auf Hardware getestet |
| ESP32-H2 | 🧪 experimentell | GPIO1 – GPIO5 | kein WLAN: braucht Thread (Border-Router) |
| ESP32-P4 | 🧪 experimentell | GPIO16 – GPIO23 | kein eigenes WLAN: Ethernet oder WLAN-Zusatzchip |
| RP2040 / RP2350 (Pico W, Pico 2 W) | 🧪 experimentell | GPIO26 – GPIO28 | eigener ADC/DMA-Code; kein Web-Installer, `.uf2` flashen |
| ESP32-C2 | ❌ nicht unterstützt | – | ADC ohne DMA |
| ESP8266 | ❌ nicht unterstützt | – | ein ADC ohne DMA; schnelles Auslesen stört das WLAN |
| BK72xx, RTL87xx, LN882x (LibreTiny) | ❌ nicht unterstützt | – | nur langsame Einzelmessungen |
| nRF52 | ❌ nicht unterstützt | – | grundsätzlich möglich, aber nur Thread und kein SNTP |

🧪 **Experimentell** heißt: kompiliert und nutzt dasselbe Messverfahren, wurde aber noch von niemandem
auf echter Hardware getestet. ESPHome zeigt für diese Chips eine Warnung. Bitte ein Issue anlegen und
berichten, wie es läuft.

### 3. Verdrahtung

**Nur die Antenne – sonst nichts.**

| Chip | Empfohlener Pin | Weitere ADC1-Pins |
|---|---|---|
| ESP32-C3 | GPIO3 | GPIO0, 1, 2, 4 |
| ESP32 | GPIO34 | GPIO32, 33, 35, 36, 37, 38, 39 |
| ESP32-S3 | GPIO1 | GPIO2 – GPIO10 |

- Den Draht auf den Pin stecken, das andere Ende bleibt **frei**. Es darf nichts berühren.
- Den ESP in die Nähe einer Steckdose oder eines Netzkabels legen und den Draht ein paar Zentimeter
  neben das Kabel führen. Nicht darum wickeln und niemals mit dem Stromnetz verbinden.
- Nur ADC1-Pins funktionieren, weil ADC2 bei eingeschaltetem WLAN belegt ist. Pins der
  experimentellen Chips: siehe „Unterstützte Chips“ oben.

> ⚠️ **Den ESP über ein USB-Netzteil an der Steckdose versorgen – nicht über eine Powerbank** oder
> einen Laptop im Akkubetrieb. Die Antenne misst gegen das Stromnetz, und das Netzteil liefert dafür
> den Bezug. Viele Powerbanks schalten sich außerdem von selbst ab, weil ein ESP so wenig Strom
> braucht – der ESP startet dann ständig neu.

### 4. Konfiguration

Es gibt zwei Wege:

**A – Fertige Firmware aus dem Browser (ganz ohne YAML)**

[![Im Browser installieren](https://img.shields.io/badge/Im%20Browser%20installieren-ESP%20Web%20Tools-1F3A5F?logo=esphome&logoColor=white)](https://baront808.github.io/esphome-grid-frequency/)

1. Den [Web-Installer](https://baront808.github.io/esphome-grid-frequency/) in Chrome oder Edge am Computer öffnen.
2. Den ESP per USB anschließen, auf **Connect** und dann **Install** klicken. Die passende Firmware für deinen
   Chip wird automatisch gewählt (Antenne am empfohlenen Pin aus Abschnitt 3).
3. Das WLAN eingeben. Home Assistant findet das Gerät von selbst.
4. Optional: Im ESPHome Device Builder beim gefundenen Gerät auf **Übernehmen** (Take control) klicken. Du
   bekommst die vollständige Konfiguration (die Dateien im Ordner [`firmware`](firmware)) und kannst Pin,
   Kalibrierung und mehr anpassen.

**B – Die Komponente in deiner eigenen Konfiguration**, z. B. zusammen mit einem Bluetooth-Proxy:

```yaml
external_components:
  - source: github://BaronT808/esphome-grid-frequency@main
    components: [grid_frequency]

time:
  - platform: sntp

sensor:
  - platform: grid_frequency
    pin: GPIO3
    update_interval: 3s
    calibration_ppm: auto
    frequency:
      name: "Netzfrequenz"
    signal_level:
      name: "Netzfrequenz Signalstärke"
    quality:
      name: "Netzfrequenz Signalqualität"
```

Mit `@main` bekommst du bei jedem Installieren die neueste Version. Wer lieber auf einem festen Stand bleibt,
trägt stattdessen die Nummer eines [Releases](https://github.com/BaronT808/esphome-grid-frequency/releases) ein,
z. B. `@v0.2.0`.

Vollständige Beispiele für jeden Chip und eines mit Bluetooth-Proxy liegen im Ordner [`examples`](examples).

| Option | Standard | Was sie macht |
|---|---|---|
| `pin` | – | ADC1-Pin mit der Antenne |
| `update_interval` | `3s` | Messfenster. Länger = ruhigerer Wert und weniger Datenbankeinträge. Bei schwachem Signal `5s` oder `10s` nehmen. |
| `calibration_ppm` | `auto` mit sntp, sonst `0` | Korrektur für den Quarz deines Boards: `auto` lernt sie aus der Internetzeit, oder ein fester Wert in ppm (Abschnitt 6) |
| `nominal_frequency` | `50` | `60` für 60-Hz-Netze |
| `min_signal_level` | `1` | Unterhalb dieser Signalstärke (%) wird keine Frequenz gemeldet |
| `min_quality` | `30` | Unterhalb dieser Signalqualität (%) wird keine Frequenz gemeldet („unbekannt“ statt eines falschen Werts) |
| `max_jump` | `0.05` | Sprungfilter in Hz. Ein Wert, der weiter springt, wird einen Messzyklus zurückgehalten und nur gemeldet, wenn der nächste Wert ihn bestätigt. `0` schaltet den Filter ab. |
| `sample_rate` | `20000` | ADC-Abtastrate in Hz (normalerweise so lassen) |

#### Optional: Optimierungshinweise von ESPHome

Beim Start zeigt ESPHome eventuell gelbe Warnungen wie `Set flash_chip: …`,
`Set minimum_chip_revision: …` oder `Set sram1_as_iram: true`. Sie haben mit der Messung nichts zu
tun. Es sind Tipps für eine kleinere Firmware und mehr IRAM (schneller Speicher), was vor allem
zusammen mit einem Bluetooth-Proxy hilft. Die Werte wurden an **deinem** Chip erkannt – also aus
**deinem eigenen Log** übernehmen und in **deine** YAML eintragen (nicht in die Komponente, sie
unterscheiden sich von Board zu Board):

```yaml
esp32:
  framework:
    type: esp-idf
    advanced:
      flash_chip: generic          # Wert aus deinem Log
      minimum_chip_revision: "3.1" # Wert aus deinem Log (nur ESP32)
      sram1_as_iram: true          # nur wenn dein Log es vorschlägt (nur ESP32)
```

Ein falscher Wert kann den Start des ESP verhindern. Unterstützt sein Bootloader „Rollback“ (steht im
Log unter Safe Mode), kehrt er von selbst zur vorherigen Firmware zurück; sonst per USB neu flashen.
Zuerst bei einem Gerät ändern und prüfen, dass es normal startet.

### 5. Sensoren und guten Platz finden

| Sensor | Bedeutung |
|---|---|
| Frequenz | Netzfrequenz in Hz. Kommt nach etwa einer Minute Anlaufzeit. |
| Signalstärke | Stärke des 50-Hz-Signals in % des ADC-Bereichs. Den Draht so verschieben, dass der Wert möglichst hoch ist. |
| Signalqualität | Anteil des Signals, der wirklich der Netzton ist. Über 50 % ist gut. |

Optionale Diagnose-Sensoren (so wie `quality` eintragen, z. B. `adc_restarts: { name: "ADC-Neustarts" }`):

| Sensor | Bedeutung |
|---|---|
| `adc_restarts` | Wie oft der Wächter den ADC seit dem Start neu gestartet hat (0,5 s ohne Messwerte) |
| `buffer_overflows` | Wie oft seit dem Start Messwerte verloren gingen; die Messung beginnt dann neu |
| `rejected_outliers` | Werte, die der Sprungfilter (`max_jump`) seit dem Start verworfen hat |
| `measured_sample_rate` | ADC-Abtastrate, gemessen gegen den ESP-Timer, in Hz |
| `calibration` | Verwendete Kalibrierung in ppm (fest eingetragen oder mit `calibration_ppm: auto` gelernt) |

Optionale Netz-Sensoren:

| Sensor | Bedeutung |
|---|---|
| `grid_time_deviation` | Wie weit eine vom Netz angetriebene Uhr gegenüber der echten Zeit vor- (+) oder nachgeht (−), in s. Summiert die Frequenzabweichung auf und wird alle 10 Minuten und vor jedem geplanten Neustart (Update) gespeichert, zählt also nach einem Neustart weiter. Zeit ohne Messung (Lücken über 30 s, Neustart, Stromausfall) zählt als genau 50 Hz. |
| `rocof` | Änderungsrate der Frequenz zwischen zwei aufeinanderfolgenden Werten, in mHz/s. Im Normalbetrieb wenige mHz/s, bei großen Störungen 100 mHz/s und mehr. |

Die Netzzeit-Abweichung ist nur so gut wie die Kalibrierung: 1 ppm Fehler (0,05 mHz) ergibt etwa 0,09 s pro Tag. Mit `calibration_ppm: auto` taugt sie für Verläufe über Stunden und Tage, nicht als exakte Kopie des offiziellen Werts.

Zum Zurücksetzen der Netzzeit auf 0 gibt es einen Knopf:

```yaml
button:
  - platform: grid_frequency
    name: "Netzzeit zurücksetzen"
```

### 6. Genauigkeit und Kalibrierung

- Die Messung richtet sich nach dem Quarz des ESP. Dessen Toleranz liegt bei einigen ppm; 20 ppm wären
  1 mHz Versatz. Das ist ein **fester Versatz**, die Änderungen der Netzfrequenz werden trotzdem richtig gemessen.
- Der Versatz kommt vom Quarz auf **deinem** Board, nicht vom Chiptyp. Jedes Board braucht seinen eigenen
  Wert; zwei Boards desselben Modells können leicht 10 ppm oder mehr auseinanderliegen.

#### Automatisch: `calibration_ppm: auto`

Der ESP kann den Fehler seines Quarzes selbst lernen. ADC und ESP-Timer laufen am selben Quarz. Der ESP vergleicht
bei jedem Zeitabgleich seinen Timer mit der Internetzeit (SNTP). Über viele Stunden zeigt die Differenz, wie
schnell oder langsam der Quarz läuft. Ein einzelner Abgleich ist um einige Millisekunden ungenau, über 24 Stunden
sind das aber nur ein paar Hundertstel ppm.

```yaml
time:
  - platform: sntp          # nötig; die Zeitquelle von Home Assistant ist zu grob

sensor:
  - platform: grid_frequency
    pin: GPIO34
    calibration_ppm: auto
    calibration:            # optional: zeigt den verwendeten Wert
      name: "Kalibrierung"
```

- **Standard:** Steht in deiner Konfiguration `time: - platform: sntp`, wird `auto` auch ohne die Zeile
  `calibration_ppm` genutzt. Ohne sntp ist der Standard `0`. Die fertige Firmware aus dem Web-Installer nutzt
  `auto`. Im Test hat der ESP32 nach etwa 10 Stunden +22,6 bis +23,2 ppm gelernt (von Hand gemessen: +23 ppm).
- **Lernzeit:** etwa 6 bis 24 Stunden, je nach Netzwerk. Bis dahin nutzt der ESP `0` oder den Wert, den er vor
  dem letzten Neustart gelernt hat. Im Log steht `still learning`, solange der Wert noch nicht fertig ist.
- Der gelernte Wert wird **gespeichert** und übersteht Neustarts und Updates. Er wird höchstens alle 6 Stunden
  neu gespeichert, und nur wenn er sich um 0,2 ppm oder mehr geändert hat, um den Flash zu schonen.
- Er **lernt weiter**: Ältere Abgleiche zählen immer weniger (Zeitkonstante 48 Stunden), so folgt er langsamen
  Änderungen durch Temperatur und Alterung.
- Stellt jemand die Uhr (Sprung von mehr als 10 s), beginnt das Lernen von vorn.
- Es wird keine Netzreferenz verwendet. Die Messung bleibt unabhängig, und genau darauf kommt es beim Vergleich
  mit anderen Quellen an.

#### Vergleich mit der Referenz

Am 7.12.2026 lag die Netzfrequenz nachmittags ungewöhnlich tief (bis 49,891 Hz). Zwei Boards
(ESP32 mit `auto`, ESP32-S3 mit festen 31 ppm) wurden mit der Integration
[Grid Frequency Monitor](https://github.com/BaronT808/ha-grid-frequency-monitor) (Energy-Charts) verglichen:

![ESP32 und ESP32-S3 im Vergleich zur Referenz](assets/comparison-2026-12-07-de.png)

- Im 1-Minuten-Mittel höchstens 6 mHz Abweichung zur Referenz, im Schnitt 0,0 mHz.
- Die beiden ESPs liegen untereinander etwa 1 mHz auseinander.
- Die Referenz hängt etwa 7 s hinter den ESPs (Verzögerung der Online-Quelle).

#### Schritt für Schritt: `calibration_ppm` selbst bestimmen

Wenn du `auto` nicht nutzen willst (z. B. ohne Internetzugang) oder den Wert prüfen möchtest, kannst du ihn
selbst ausmessen.

Du brauchst eine Referenz in Home Assistant, z. B. den Frequenz-Sensor der Integration
[Grid Frequency Monitor](https://github.com/BaronT808/ha-grid-frequency-monitor).

1. **Laufen lassen.** Den ESP mindestens 6 Stunden, am besten über Nacht, ohne Neustart und ohne
   Firmware-Update laufen lassen. Die erste Stunde nach einem Neustart nicht mitzählen, dann pendelt
   sich die gemessene Abtastrate noch ein.
2. **Beide mitteln.** In Home Assistant zwei Helfer vom Typ *Statistik* anlegen
   (Einstellungen → Geräte & Dienste → Helfer → Helfer erstellen → Statistik):
   einen für die ESP-Frequenz, einen für die Referenz. Merkmal *Mittelwert*, maximales Alter `8:00:00`,
   Stichprobengröße `20000` (reicht für 8 Stunden bei 3 s). Warten, bis beide das ganze Fenster abdecken.
3. **Rechnen.** Beide Mittelwerte ablesen und die Differenz in mHz bilden:
   `Δ = Mittel ESP − Mittel Referenz` (in Hz × 1000).
   Dann `calibration_ppm = −Δ ÷ 0,05` (bei 60-Hz-Netzen: `−Δ ÷ 0,06`).
   Ist schon ein `calibration_ppm` gesetzt, das Ergebnis zum bisherigen Wert **addieren**.
4. **Eintragen und prüfen.** Den Wert in die YAML schreiben, installieren und noch eine Nacht vergleichen.
   Die mittlere Differenz sollte jetzt innerhalb von etwa ±0,2 mHz liegen.

Beispiel: Über eine Nacht zeigte der ESP32 im Mittel 1,16 mHz weniger als die Referenz.
`−(−1,16) ÷ 0,05 = +23,2` → `calibration_ppm: 23`. Ein zweites Board lag bei −1,57 mHz → `calibration_ppm: 31`.

Tipps: Der Wert ändert sich mit Temperatur und Alterung um einige ppm, also etwa einmal im Jahr
nachprüfen. Einzelwerte der Referenz können ein paar Sekunden hinterherhängen; das mittelt sich über
Stunden heraus.
- Ergebnisse mit simulierten Signalen: sauberes Signal < 0,01 mHz Fehler, mit starken Oberwellen
  < 0,3 mHz, sehr schwaches Signal mit 10-s-Fenster < 2 mHz. Die echten Werte hängen von der Antenne
  und den elektrischen Störungen in der Umgebung ab.

### 7. Fehlersuche

| Was du siehst | Bedeutung |
|---|---|
| Frequenz in der ersten Minute „unbekannt“ | Normal: Zuerst wird die Abtastrate gemessen. |
| Frequenz bleibt „unbekannt“ | Signalstärke unter `min_signal_level` oder Qualität unter `min_quality`. Den Draht näher an ein Netzkabel legen. |
| Signalstärke springt, Gerät ist immer wieder nicht erreichbar | Meist eine Powerbank. Ein USB-Netzteil an der Steckdose nehmen (Abschnitt 3). |
| `No ADC data … restarting the ADC` im Log | Der ADC hat keine Messwerte mehr geliefert (beim ESP32-S3 beobachtet). Die Komponente startet ihn selbst neu; nach etwa einer Minute ist die Frequenz wieder da. |
| `Jump to … held back` im Log | Der Sprungfilter prüft einen ungewöhnlichen Wert. Ab und zu normal; passiert das ständig, ist das Signal schlecht. |
| Wert springt um mehrere mHz | Schwaches Signal. `update_interval` auf `5s` oder `10s` erhöhen. |
| `ADC buffer overflow` im Log | Der ESP war zu beschäftigt, um die Messwerte abzuholen. Die Messung startet von selbst neu. Passiert das oft, `update_interval` erhöhen oder andere aufwendige Komponenten entfernen. |
| `GPIO… is not an ADC1 pin` | Einen Pin aus der Tabelle in Abschnitt 3 wählen. |

### 8. Dank und Lizenz

- Idee und Messprinzip (Drahtantenne, Phasenmethode) stammen von
  **[GridFrequency](https://github.com/bertrik/GridFrequency) von Bertrik Sikken / revspace**
  (MIT-Lizenz). Vielen Dank! Diese Komponente ist eine eigenständige Umsetzung für ESPHome; Code aus
  diesem Projekt wurde nicht übernommen.

Die Lizenz in einfachen Worten:

Copyright (C) 2026 BaronT808

- Dieses Projekt steht unter der **[GNU General Public License v3.0](LICENSE)** (GPL-3.0).
- **Du darfst** es kostenlos nutzen, verändern und weitergeben – privat und kommerziell.
- **Du musst**, wenn du es weitergibst: den vollständigen Quellcode ebenfalls unter der GPL-3.0
  veröffentlichen, den Urheberrechtshinweis behalten und angeben, was du geändert hast.
- **Was nicht geht:** daraus oder aus einer darauf aufbauenden Version ein geschlossenes Produkt machen.
- Es gibt keine Gewährleistung.
