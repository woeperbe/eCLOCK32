# eClock32

Firmware for the **eClock32**: an ESP32 clock on a 32 x 8 LED matrix (MAX7219 modules) with temperature and
humidity (and pressure), a built-in web setup page, live display emulation, SQL logging, price tickers
(Brent oil, gold, electricity), optional P1 meter support, Pushover notifications and cloud backup of the settings.

Companion apps (Android and iOS) read the clock's own setup page and show its live display.

## What it looks like
These are drawn illustrations, not photos or screenshots.

<p>
<img src="docs/display.png" alt="The LED display showing the time, the temperature and the humidity" width="46%">
<img src="docs/app.png" alt="The Android app showing the clock" width="26%">
</p>

The clock shows the time, then scrolls through the temperature, humidity and the other readings you switch on.
The Android and iOS apps show the same display live, with the 24 hour chart and today's and all-time minimum and maximum.

## Wiring
![eClock32 wiring diagram](docs/schematic.png)

| Part | ESP32 pin |
|---|---|
| MAX7219 matrix DIN | GPIO27 |
| MAX7219 matrix CS / LOAD | GPIO26 |
| MAX7219 matrix CLK | GPIO25 |
| I2C SDA (AHT10 / AHT20, BMP180 / BMP280) | GPIO21 |
| I2C SCL | GPIO22 |
| AM2302 / DHT22 data (alternative sensor) | GPIO23 |

The matrix is four 8x8 FC16 modules in a row (32 x 8 dots) and runs on 5 V. The sensors run on 3.3 V.
Vector version: [docs/schematic.svg](docs/schematic.svg).

## Build
- Arduino IDE 2 or `arduino-cli` with the ESP32 core (Arduino-ESP32 3.x).
- Board: ESP32 Dev Module, 4 MB flash, partition scheme *Minimal SPIFFS*, 240 MHz.
- `build.cmd` shows the `arduino-cli` command line.
- Libraries (Library Manager; list taken from the #includes, check the names): Adafruit AHTX0, Adafruit BMP085, Adafruit BMP280, Adafruit Unified Sensor,
  ArduinoFTPClient, ArduinoJson 7, DHT sensor library, Dusk2Dawn, ESPhash, MD_MAX72XX, MD_Parola, MySQL Connector Arduino,
  TelnetSpy, Time, WiFiManager.
- Open `eClock32Claude.ino`. The other files in the folder are part of the sketch.

## First start
The clock opens a Wi-Fi access point (WiFiManager) to pick your network, then its setup page is at `http://<clock>/`.
SQL server, user, password, API keys and so on are entered there; **none are in this repository**.

## Things to set before you build for yourself
- `License.h`: `LICENSE_SECRET` is a placeholder. The P1 meter code needs a license key made from your own secret.
- `SetSpecificNodeParameters()` (end of the .ino): per-clock overrides by host name, empty here.
- The firmware still contains the author's server names for updates (`update.woeper.be`), the optional relay
  (`erelay.woeper.be`) and a web icon. Replace them if you run your own, and switch off the automatic updates
  on the setup page if you do not want to use the author's server.

## Status
Version 2.6.0. Work in progress, shared as is.

## Third-party libraries
The source of this project is MIT. The libraries it uses are installed separately (not included here) and keep their own
licences. As far as I could check, and **please verify before you distribute a compiled firmware**:

| Library | Licence |
|---|---|
| ArduinoJson, DHT sensor library, TelnetSpy, WiFiManager | MIT |
| Adafruit AHTX0 / BMP085 / BMP280 | BSD |
| Adafruit Unified Sensor | Apache 2.0 |
| MD_MAX72XX, MD_Parola | LGPL 2.1 |
| Time, Arduino-ESP32 core | LGPL 2.1 |
| MySQL Connector Arduino | GPL 2 (as published by its author) |
| ArduinoFTPClient (pschatzmann) | GPL 3 |
| Dusk2Dawn, ESPhash | no licence found: check with the author |

Notes:
- A compiled firmware contains these libraries, so its licence is more than MIT. The GPL libraries (MySQL Connector,
  ArduinoFTPClient) matter most: GPL 2 and GPL 3 are not compatible with each other, so do not publish ready-made binaries
  without sorting this out. Building the firmware yourself from this source is not affected.
- The font tables (`Parola_Fonts_data.h`, `Woeper_Fonts.h`, `Segments_Font.h`) use the data format of the MD_MAX72XX
  example fonts. If you reuse them, treat them as possibly LGPL 2.1.

## Licence
MIT, see [LICENSE](LICENSE).
