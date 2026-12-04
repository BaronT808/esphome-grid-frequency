# ESPHome Grid Frequency

**[English](#english) · [Deutsch](#deutsch)**

---

## English

Measures the **mains grid frequency** with an ESP32, ESP32-C3 or ESP32-S3 – **without any connection
to the mains**. A piece of wire on an analog pin picks up the 50 Hz hum that every power cable in the
house radiates. The result appears in Home Assistant as a sensor with about 1 mHz resolution.

Works on its own or together with other ESPHome functions, e.g. a Bluetooth proxy.
It is the local, independent source for the [Grid Frequency Monitor](https://github.com/BaronT808/ha-grid-frequency-monitor) integration.

> ⚠️ **Early version, not yet tested on real hardware.** The measuring core passes the tests with
> simulated signals; real-world results are still to come.

### 1. About this project

I am not a programmer. The code and this repository were created by **Claude (Anthropic's AI
assistant)** in conversation with me. I test on my own devices and decide what goes in. I can report
problems and test, but I cannot review the code myself like a developer would.

The idea and the measuring principle come from [GridFrequency](https://github.com/bertrik/GridFrequency)
by **Bertrik Sikken / revspace** – see section 8.

### 2. What you need

| Part | Notes |
|---|---|
| ESP32, ESP32-C3 or ESP32-S3 | e.g. Luatos CORE-ESP32-C3 or any ESP32 DevKit |
| About 20 cm insulated wire | e.g. a Dupont jumper wire; thickness does not matter |
| USB power supply | a normal phone charger |
| ESPHome | e.g. the ESPHome Device Builder app in Home Assistant |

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
- Only ADC1 pins work, because ADC2 is blocked while Wi-Fi is on.

### 4. Configuration

```yaml
external_components:
  - source: github://BaronT808/esphome-grid-frequency@main
    components: [grid_frequency]

sensor:
  - platform: grid_frequency
    pin: GPIO3
    update_interval: 1s
    calibration_ppm: 0
    frequency:
      name: "Grid frequency"
    signal_level:
      name: "Grid frequency signal level"
    quality:
      name: "Grid frequency signal quality"
```

Complete examples for every chip and one with a Bluetooth proxy are in the folder [`examples`](examples).

| Option | Default | What it does |
|---|---|---|
| `pin` | – | ADC1 pin with the antenna |
| `update_interval` | `1s` | Measuring window. Longer = steadier value. With a weak signal use `5s` or `10s`. |
| `calibration_ppm` | `0` | Correction for the crystal of your board (section 6) |
| `nominal_frequency` | `50` | `60` for 60 Hz grids |
| `min_signal_level` | `1` | Below this signal level (%) no frequency is published |
| `sample_rate` | `20000` | ADC sample rate in Hz (normally leave it) |

### 5. Sensors and finding a good spot

| Sensor | Meaning |
|---|---|
| Frequency | Grid frequency in Hz. Published after a warm-up of about one minute. |
| Signal level | Strength of the 50 Hz signal in % of the ADC range. Move the wire until this is as high as possible. |
| Signal quality | Share of the signal that really is the grid tone. Above 50 % is good. |

### 6. Accuracy and calibration

- The measurement follows the crystal of the ESP. Its tolerance is a few ppm; 20 ppm would mean
  1 mHz offset. This is a **fixed offset**, the changes of the grid frequency are measured correctly anyway.
- To remove it, compare the average over a day with a reference (e.g. the Grid Frequency Monitor
  integration) and enter the difference as `calibration_ppm`: offset in mHz ÷ 0.05 = ppm, sign reversed.
  Example: your meter shows 0.8 mHz too high on average → `calibration_ppm: -16`.
- Simulated results: clean signal < 0.01 mHz error, with strong harmonics < 0.3 mHz, very weak signal
  with a 10 s window < 2 mHz. Real values depend on the antenna and the electrical noise around it.

### 7. Troubleshooting

| What you see | Meaning |
|---|---|
| Frequency "unknown" in the first minute | Normal: the sample rate is measured first. |
| Frequency stays "unknown" | Signal level below `min_signal_level`. Move the wire closer to a power cable. |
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

> ⚠️ **Frühe Version, noch nicht mit echter Hardware getestet.** Der Rechenkern besteht die Tests mit
> simulierten Signalen; Ergebnisse aus der Praxis stehen noch aus.

### 1. Über dieses Projekt

Ich bin kein Programmierer. Der Code und dieses Repository wurden von **Claude (KI-Assistent von
Anthropic)** im Gespräch mit mir erstellt. Ich teste auf meinen eigenen Geräten und entscheide, was
reinkommt. Ich kann Fehler melden und testen, den Code selbst aber nicht wie ein Entwickler prüfen.

Idee und Messprinzip stammen von [GridFrequency](https://github.com/bertrik/GridFrequency)
von **Bertrik Sikken / revspace** – siehe Abschnitt 8.

### 2. Was du brauchst

| Teil | Hinweis |
|---|---|
| ESP32, ESP32-C3 oder ESP32-S3 | z. B. Luatos CORE-ESP32-C3 oder ein beliebiges ESP32-DevKit |
| Etwa 20 cm isolierter Draht | z. B. ein Dupont-Steckkabel; die Dicke ist egal |
| USB-Netzteil | ein normales Handy-Ladegerät |
| ESPHome | z. B. die App ESPHome Device Builder in Home Assistant |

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
- Nur ADC1-Pins funktionieren, weil ADC2 bei eingeschaltetem WLAN belegt ist.

### 4. Konfiguration

```yaml
external_components:
  - source: github://BaronT808/esphome-grid-frequency@main
    components: [grid_frequency]

sensor:
  - platform: grid_frequency
    pin: GPIO3
    update_interval: 1s
    calibration_ppm: 0
    frequency:
      name: "Netzfrequenz"
    signal_level:
      name: "Netzfrequenz Signalstärke"
    quality:
      name: "Netzfrequenz Signalqualität"
```

Vollständige Beispiele für jeden Chip und eines mit Bluetooth-Proxy liegen im Ordner [`examples`](examples).

| Option | Standard | Was sie macht |
|---|---|---|
| `pin` | – | ADC1-Pin mit der Antenne |
| `update_interval` | `1s` | Messfenster. Länger = ruhigerer Wert. Bei schwachem Signal `5s` oder `10s` nehmen. |
| `calibration_ppm` | `0` | Korrektur für den Quarz deines Boards (Abschnitt 6) |
| `nominal_frequency` | `50` | `60` für 60-Hz-Netze |
| `min_signal_level` | `1` | Unterhalb dieser Signalstärke (%) wird keine Frequenz gemeldet |
| `sample_rate` | `20000` | ADC-Abtastrate in Hz (normalerweise so lassen) |

### 5. Sensoren und guten Platz finden

| Sensor | Bedeutung |
|---|---|
| Frequenz | Netzfrequenz in Hz. Kommt nach etwa einer Minute Anlaufzeit. |
| Signalstärke | Stärke des 50-Hz-Signals in % des ADC-Bereichs. Den Draht so verschieben, dass der Wert möglichst hoch ist. |
| Signalqualität | Anteil des Signals, der wirklich der Netzton ist. Über 50 % ist gut. |

### 6. Genauigkeit und Kalibrierung

- Die Messung richtet sich nach dem Quarz des ESP. Dessen Toleranz liegt bei einigen ppm; 20 ppm wären
  1 mHz Versatz. Das ist ein **fester Versatz**, die Änderungen der Netzfrequenz werden trotzdem richtig gemessen.
- Zum Herausrechnen den Tagesmittelwert mit einer Referenz vergleichen (z. B. der Integration Grid
  Frequency Monitor) und die Differenz als `calibration_ppm` eintragen: Versatz in mHz ÷ 0,05 = ppm,
  mit umgekehrtem Vorzeichen. Beispiel: Dein Messgerät zeigt im Mittel 0,8 mHz zu viel → `calibration_ppm: -16`.
- Ergebnisse mit simulierten Signalen: sauberes Signal < 0,01 mHz Fehler, mit starken Oberwellen
  < 0,3 mHz, sehr schwaches Signal mit 10-s-Fenster < 2 mHz. Die echten Werte hängen von der Antenne
  und den elektrischen Störungen in der Umgebung ab.

### 7. Fehlersuche

| Was du siehst | Bedeutung |
|---|---|
| Frequenz in der ersten Minute „unbekannt“ | Normal: Zuerst wird die Abtastrate gemessen. |
| Frequenz bleibt „unbekannt“ | Signalstärke unter `min_signal_level`. Den Draht näher an ein Netzkabel legen. |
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
