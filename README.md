# Buizenbak-Monitor

An ESP32 board that logs when Oomsjaak's Buizenbak is switched on, when it is switched off, and how long it was on. The log is kept on an SD card and can be viewed and downloaded from a web page served by the board.

**Note that this digital device DOES NOT connect to or even impact the analog (sound) part of the Buizenbak, it is completely isolated from that.**

## How it works

Oomsjaak's Buizenbak powers the board. When Oomsjaak's Buizenbak is switched off, the board stays powered for a few seconds, while a separate signal on an input pin goes low at once. The board uses those seconds to write the `OFF` line.

The date and time come from the internet (NTP), in the Europe/Amsterdam time zone. Adjustment for Daylight Savings time is done automatically.

## Hardware

- LilyGO TTGO T-Display ESP32 board (`ttgo-t1`); its display is not used
- SD card module (SPI)
- A power supply that keeps the board running for a few seconds after Oomsjaak's Buizenbak is switched off

| Connection | GPIO |
|---|---|
| Power signal from Oomsjaak's Buizenbak (high = on, low = off) | 27 |
| SD MISO | 33 |
| SD MOSI | 26 |
| SD SCK | 25 |
| SD CS | 32 |

**GPIO27 accepts 3.3 V at most.** Use a voltage divider for a 5 V or 12 V signal, and connect the grounds of Oomsjaak's Buizenbak and the board.

The SD card must be formatted as FAT or exFAT.

## Installation

You need [PlatformIO](https://platformio.org/) (for example the VS Code extension).

1. Copy `include/secrets.example.h` to `include/secrets.h` and fill in your Wi-Fi networks. The board connects to the strongest one. `secrets.h` is not stored in Git.
2. In `platformio.ini`, set `upload_port` and `monitor_port` to the port of your board (now `COM5`).
3. Upload the web page: **Upload Filesystem Image**, or `pio run -t uploadfs`.
4. Upload the program: **Upload**, or `pio run -t upload`.
5. Open the serial monitor (115200 baud) to find the board's IP address.

## Web page

Open `http://<IP address of the board>/`. The page shows:

- the current date and time
- how long Oomsjaak's Buizenbak has been on in this session
- **Show log**: the last 20 entries of the log as a table, newest first
- **Download log**: saves `PowerLog.txt` to your computer

| Address | Returns |
|---|---|
| `/` | the web page |
| `/data` | date and time, on/off state and seconds on, as JSON |
| `/log` | the log as plain text |
| `/download` | the log as a file download |

The page has no password: anyone on the same network can open it.

## Files on the SD card

`PowerLog.txt` has one line per event: date, time, `ON` or `OFF`, and for `OFF` the time Oomsjaak's Buizenbak was on (hours:minutes:seconds).

```
2026-12-26,20:15:03,ON
2026-12-26,22:47:41,OFF,02:32:38
```

`Restarts.txt` has one line for each start of the board, with the reason (power on, crash, watchdog, brownout and so on). It is written once the time has been received, so a start without network time is not listed.

## Limitations

- The board has no battery-backed clock. Without Wi-Fi, or when Oomsjaak's Buizenbak is switched off before the time has been received, date and time are logged as `unknown`. The time Oomsjaak's Buizenbak was on is still recorded.
- If the board restarts while Oomsjaak's Buizenbak stays on, a second `ON` line is written and the time on counts from that restart.
