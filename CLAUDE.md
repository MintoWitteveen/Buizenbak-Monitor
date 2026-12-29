# CLAUDE.md

ESP32 (Arduino framework, PlatformIO) firmware that logs when Oomsjaak's Buizenbak is switched on and off. See README.md for wiring, the log format and the web page.

## Commands

```
pio run                                # build the firmware for both boards
pio run -e ttgo-t8-s2 -t buildfs       # build the filesystem image (data/)
pio run -e ttgo-t8-s2 -t upload        # upload the firmware
pio run -e ttgo-t8-s2 -t uploadfs      # upload the web pages and the picture
pio device monitor -e ttgo-t8-s2       # serial monitor, 115200 baud
```

If `pio` is not on the PATH: `~/.platformio/penv/Scripts/pio.exe`.

There are no automated tests. Check a change by building it; behaviour can only be checked on the board.

There are two boards, with the same functions:

| Environment | Board | Port | Web page |
|---|---|---|---|
| `ttgo-t8-s2` | LilyGO TTGO T8 ESP32-S2 V1.1, SD slot on the board | COM17 | `buizenbak.local` |
| `ttgo-t1` | LilyGO TTGO T-Display (display deliberately unused), separate SD module | COM5 | `buizenbakmwi.local` |

Always give `-e` when uploading: without it both boards are written. Don't upload to another port: other boards may be connected to this PC.

Every upload restarts the board: the log gets an estimated `OFF` line and a new session. After a change in `data/` only, `uploadfs` is enough; after a change in the code only, `upload`.

## Layout

| File | Contents |
|---|---|
| `src/main.cpp` | setup and loop, watchdog, the `.local` name (mDNS) |
| `src/PowerLog.cpp` | the task that watches the power signal and writes the log |
| `src/SdFat.cpp` | SD card access |
| `src/Webserver.cpp` | HTTP routes and page placeholders |
| `src/Config.cpp` | the settings of the config page (`Config.txt` on the SD card) |
| `src/Wifi.cpp`, `src/NTP.cpp` | Wi-Fi and time |
| `include/defines.h` | settings per board (pins, names), other settings and all shared declarations |
| `data/index.html`, `data/config.html` | the web page and the config page (SPIFFS) |
| `Wifi.example.txt` | example of `Wifi.txt` for the SD card |
| `build_time.py` | defines `COMPILED_AT` for the `%COMPILED%` placeholder, which no page uses at the moment |

## Rules

- **Watchdog:** it guards `setup()` (`WATCHDOG_STARTUP_S`) and `loop()` (`WATCHDOG_TIMEOUT_S`). Keep the waiting times in `setup()` together well below the first one. In a test on the ESP32-S2 it took twice the set time (24 s instead of 12).
- **Power signal:** GPIO17 on both boards, on purpose: the user wants the same pin everywhere. Pins that can't be shared: 27 (memory on the ESP32-S2) and 4 (display backlight on the T-Display).
- **Boards:** everything that differs is in the `BOARD_...` blocks at the top of `defines.h`. The ESP32-S2 has one core (never pin a task to core 1; use `ARDUINO_RUNNING_CORE`) and uses GPIO26 to 32 for its memory. Build for both boards after a change in the code.
- **Power-off logging comes first.** The board only has a few seconds of power after the signal goes low. `PowerLogTask` runs at a higher priority than `loop()` and starts first in `setup()`. Don't add anything that can delay it.
- **SD card:** only `PowerLogTask` writes. All card access goes through the functions in `SdFat.cpp`, which hold the SD lock; don't use `sd` or `SdFile` elsewhere. Keep each locked operation short.
- **`SdPaused`:** nothing may touch the card for `SD_PAUSE_US` after the `OFF` line has been written, or after a start with the signal low, because the power can go during a write. The functions in `SdFat.cpp` then fail without setting `SdReady` to false, and the web server answers 423. Don't add card access that gets around it.
- **`Session.txt`** on the card holds the estimated `OFF` line for a session that ends without one. `CloseSession()` adds it to the log only when the last log line is an `ON` line. The log format is also parsed in `data/index.html`: change both together.
- **Tube runtime** = `tube_start_hours` from `Config.txt` + all `OFF` durations in the log + the current session. The pickup element has the same total with `pickup_start_hours`; its name is `pickup_name` (free text: use `JsonText()` in JSON and `textContent` on a page). `LogTotal` reads the log in small pieces from `PowerLogTask`; keep it that way.
- **`/log`** sends only the end of the log: `ENTRY_SIZE` bytes for each row of the table (`log_lines` in `Config.txt`), plus some extra. Enlarge `ENTRY_SIZE` when the log lines get longer.
- **The GitHub repository is public.** The photo `data/buizenbak.jpg` and `pictures/` are deliberately not in it.
- **Web server** handlers run in their own task. Read shared strings under `LOCK_VALUES()`.
- **Config:** `PowerLogTask` reads and writes `Config.txt` in `ConfigStep()`; the web server uses `GetConfig()` and `SaveConfig()`. The comment at the top of `Config.cpp` says what to change for a new setting. The password goes with every POST to `/config`; there are no sessions. Never put a password in the code, print it, or serve `Config.txt`.
- **`data/index.html`** and **`data/config.html`** must not contain percent signs other than the `%NAME%` placeholders: the template processor treats them as placeholders (no CSS percentages, no JavaScript modulo). After changing one, the filesystem image must be uploaded again.
- **Include order** in `defines.h`: `SPIFFS.h` before `SdFat.h`.
- **Names:** `LOCAL_NAME` is the address of the web page (without `.local`), different for each board, `HOSTNAME` the name the router sees. They differ on purpose.
- **README.md:** the sentences about the isolation from the analog part and about Daylight Savings time were written by the user. Leave them as they are.
- **Time** may be unavailable. Check `TimeIsSet()` before using it; the log writes `unknown`.
- **Wi-Fi networks** are in `Wifi.txt` on the SD card, read by `LoadNetworks()` in `Wifi.cpp`; `Wifi.example.txt` shows the format. Never commit a real `Wifi.txt`, print passwords, or serve the file from the web server.
- Library and platform versions are pinned in `platformio.ini`; don't upgrade them without being asked.
- Project code is built with `-Wall -Wextra` and compiles without warnings. Keep it that way.
