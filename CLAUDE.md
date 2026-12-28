# CLAUDE.md

ESP32 (Arduino framework, PlatformIO) firmware that logs when Oomsjaak's Buizenbak is switched on and off. See README.md for wiring, the log format and the web page.

## Commands

```
pio run                 # build the firmware
pio run -t buildfs      # build the filesystem image (data/)
pio run -t upload       # upload the firmware
pio run -t uploadfs     # upload the web pages and the picture
pio device monitor      # serial monitor, 115200 baud
```

If `pio` is not on the PATH: `~/.platformio/penv/Scripts/pio.exe`.

There are no automated tests. Check a change by building it; behaviour can only be checked on the board.

The board is a LilyGO TTGO T-Display on COM5; its display is deliberately unused. Don't upload to another port: other boards may be connected to this PC.

Every upload restarts the board: the log gets an estimated `OFF` line and a new session. After a change in `data/` only, `uploadfs` is enough; after a change in the code only, `upload`.

## Layout

| File | Contents |
|---|---|
| `src/main.cpp` | setup and loop, watchdog, the name `buizenbak.local` (mDNS) |
| `src/PowerLog.cpp` | the task that watches the power signal and writes the log |
| `src/SdFat.cpp` | SD card access and SD pins |
| `src/Webserver.cpp` | HTTP routes and page placeholders |
| `src/Config.cpp` | the settings of the config page (`Config.txt` on the SD card) |
| `src/Wifi.cpp`, `src/NTP.cpp` | Wi-Fi and time |
| `include/defines.h` | settings and all shared declarations |
| `data/index.html`, `data/config.html` | the web page and the config page (SPIFFS) |
| `Wifi.example.txt` | example of `Wifi.txt` for the SD card |
| `build_time.py` | defines `COMPILED_AT` for the `%COMPILED%` placeholder, which no page uses at the moment |

## Rules

- **Power-off logging comes first.** The board only has a few seconds of power after the signal goes low. `PowerLogTask` runs at a higher priority than `loop()` and starts first in `setup()`. Don't add anything that can delay it.
- **SD card:** only `PowerLogTask` writes. All card access goes through the functions in `SdFat.cpp`, which hold the SD lock; don't use `sd` or `SdFile` elsewhere. Keep each locked operation short.
- **`Session.txt`** on the card holds the estimated `OFF` line for a session that ends without one. `CloseSession()` adds it to the log only when the last log line is an `ON` line. The log format is also parsed in `data/index.html`: change both together.
- **Tube runtime** = `tube_start_hours` from `Config.txt` + all `OFF` durations in the log + the current session. `LogTotal` reads the log in small pieces from `PowerLogTask`; keep it that way.
- **`/log`** sends only the end of the log: `ENTRY_SIZE` bytes for each row of the table (`log_lines` in `Config.txt`), plus some extra. Enlarge `ENTRY_SIZE` when the log lines get longer.
- **The GitHub repository is public.** The photo `data/buizenbak.jpg` and `pictures/` are deliberately not in it.
- **Web server** handlers run in their own task. Read shared strings under `LOCK_VALUES()`.
- **Config:** `PowerLogTask` reads and writes `Config.txt` in `ConfigStep()`; the web server uses `GetConfig()` and `SaveConfig()`. The comment at the top of `Config.cpp` says what to change for a new setting. The password goes with every POST to `/config`; there are no sessions. Never put a password in the code, print it, or serve `Config.txt`.
- **`data/index.html`** and **`data/config.html`** must not contain percent signs other than the `%NAME%` placeholders: the template processor treats them as placeholders (no CSS percentages, no JavaScript modulo). After changing one, the filesystem image must be uploaded again.
- **Include order** in `defines.h`: `SPIFFS.h` before `SdFat.h`.
- **Names:** `LOCAL_NAME` is the address of the web page (`buizenbak.local`), `HOSTNAME` the name the router sees. They differ on purpose.
- **README.md:** the sentences about the isolation from the analog part and about Daylight Savings time were written by the user. Leave them as they are.
- **Time** may be unavailable. Check `TimeIsSet()` before using it; the log writes `unknown`.
- **Wi-Fi networks** are in `Wifi.txt` on the SD card, read by `LoadNetworks()` in `Wifi.cpp`; `Wifi.example.txt` shows the format. Never commit a real `Wifi.txt`, print passwords, or serve the file from the web server.
- Library and platform versions are pinned in `platformio.ini`; don't upgrade them without being asked.
- Project code is built with `-Wall -Wextra` and compiles without warnings. Keep it that way.
