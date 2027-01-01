# CLAUDE.md

ESP32 (Arduino framework, PlatformIO) firmware that logs when Oomsjaak's Buizenbak is switched on and off. See README.md for wiring, the log format and the web page.

## Commands

```
pio run                                  # build the firmware for all boards
pio run -e Buizenbak-Monitor -t buildfs  # build the filesystem image (data/)
pio run -e Buizenbak-Monitor -t upload   # upload the firmware
pio run -e Buizenbak-Monitor -t uploadfs # upload the web pages and the picture
pio device monitor -e Buizenbak-Monitor  # serial monitor, 115200 baud
```

If `pio` is not on the PATH: `~/.platformio/penv/Scripts/pio.exe`.

There are no automated tests. Check a change by building it; behaviour can only be checked on the board.

There are three boards, with the same functions:

| Environment | Board | Port | Web page |
|---|---|---|---|
| `Buizenbak-Monitor` | ESP32-WROOM-32: the one that is built into the amplifier | COM18 | `buizenbak-monitor.local` |
| `ttgo-t8-s2` | LilyGO TTGO T8 ESP32-S2 V1.1 | COM20 | `buizenbak-monitor-t8.local` |
| `ttgo-t1` | LilyGO TTGO T-Display (display deliberately unused) | COM5 | `buizenbak-monitor-mwi.local` |

Always give `-e` when uploading: without it all boards are written. Don't upload to another port: other boards may be connected to this PC.

Every upload restarts the board: the log gets an estimated `OFF` line and a new session. After a change in `data/` only, `uploadfs` is enough; after a change in the code only, `upload`.

## Layout

| File | Contents |
|---|---|
| `src/main.cpp` | setup and loop, watchdog, the `.local` name (mDNS) |
| `src/PowerLog.cpp` | the task that watches the power signal and writes the log |
| `src/SdFat.cpp`, `src/FlashStore.cpp` | storage: the SD card, or with `LOG_IN_FLASH` the memory of the board; the same functions. All boards have `LOG_IN_FLASH`, so `SdFat.cpp` is not used |
| `partitions_log_in_flash.csv` | flash layout for `LOG_IN_FLASH` |
| `src/Webserver.cpp` | HTTP routes and page placeholders |
| `src/Config.cpp` | the settings of the config page (`Config.txt`) |
| `src/Wifi.cpp`, `src/NTP.cpp` | Wi-Fi and time |
| `include/defines.h` | settings per board (pins, names), other settings and all shared declarations |
| `data/index.html`, `data/config.html`, `data/usage.html` | the web page, the config page and the usage per day (SPIFFS) |
| `Wifi.example.txt` | the format of `Wifi.txt` |
| `build_time.py` | defines `COMPILED_AT` for the `%COMPILED%` placeholder, which no page uses at the moment |

## Rules

- **Watchdog:** it guards `setup()` (`WATCHDOG_STARTUP_S`) and `loop()` (`WATCHDOG_TIMEOUT_S`). Keep the waiting times in `setup()` together well below the first one. In a test on the ESP32-S2 it took twice the set time (24 s instead of 12).
- **Power signal:** GPIO17 on all boards, on purpose: the user wants the same pin everywhere. Pins that can't be shared: 27 (memory on the ESP32-S2) and 4 (display backlight on the T-Display).
- **Boards:** everything that differs is in the `BOARD_...` blocks at the top of `defines.h`. The ESP32-S2 has one core (never pin a task to core 1; use `ARDUINO_RUNNING_CORE`) and uses GPIO26 to 32 for its memory. Build for all boards after a change in the code.
- **Power-off logging comes first.** The board only has a few seconds of power after the signal goes low. `PowerLogTask` runs at a higher priority than `loop()` and starts first in `setup()`. Don't add anything that can delay it.
- **Storage:** the boards don't use an SD card any more; the README leaves it out on purpose. Older names (`MintoSD`, `SdReady`, `SdPaused`) and "the card" in comments mean the memory of the board. Only `PowerLogTask` writes. All access goes through the functions in `SdFat.cpp` or `FlashStore.cpp` (keep both the same), which hold a lock; don't use `sd` or `SdFile` elsewhere. Keep each locked operation short.
- **`SdPaused`:** nothing may touch the files for `SD_PAUSE_US` after the `OFF` line has been written, or after a start with the signal low, because the power can go during a write. The storage functions then fail without setting `SdReady` to false, and the web server answers 423. Don't add access that gets around it.
- **`Session.txt`** holds the estimated `OFF` line for a session that ends without one. `CloseSession()` adds it to the log only when the last log line is an `ON` line. The log format is also parsed in `data/index.html` and `data/usage.html`: change them together.
- **`LOG_IN_FLASH`:** the files are on LittleFS in the partition `log`. Its subtype 0x40 keeps SPIFFS and `uploadfs` away from it; don't change that or its place, or the log is lost. This LittleFS version ignores `O_APPEND`: `WriteText()` goes to the end itself. The memory is only formatted when it never was before. While there is no `Wifi.txt`, the files are copied from an SD card, if there is one; not on a board without SD pins in `defines.h` (`Buizenbak-Monitor`).
- **New log:** `ConfigStep()` first saves the new start hours with `new_log=1`, then renames the log to `OldLog.txt`, then removes that mark, so a power cut in between is finished at the next start. Keep that order.
- **Full memory:** the logs leave `STORAGE_RESERVE` bytes free. At that point `AppendFile()` skips the line but reports success, on purpose: a write that really fails sets `SdReady` to false, and then the downloads, the config page and "new log" stop too. `/data` has a `warning` text below `STORAGE_LOW`. `Restarts.txt` is moved to `OldRestarts.txt` at `MAX_RESTART_LOG`.
- **BOOT button** (GPIO0) held for 10 s in `loop()` clears the password of the config page. A serial port that sets only DTR presses it too.
- **Setup network:** without a known Wi-Fi network the board makes `SETUP_NAME`, with a password made up at the first start (`setup_password`). It is only shown on the config page and on the serial monitor.
- **Tube runtime** = `tube_start_hours` from `Config.txt` + all `OFF` durations in the log + the current session. The pickup element has the same total with `pickup_start_hours`; its name is `pickup_name` (free text: use `JsonText()` in JSON and `textContent` on a page). `LogTotal` reads the log in small pieces from `PowerLogTask`; keep it that way.
- **`/log`** sends only the end of the log: `ENTRY_SIZE` bytes for each row of the table (`log_lines` in `Config.txt`), plus some extra. Enlarge `ENTRY_SIZE` when the log lines get longer.
- **The GitHub repository is public.** The photo `data/buizenbak.jpg` and `pictures/` are deliberately not in it.
- **Web server** handlers run in their own task. Read shared strings under `LOCK_VALUES()`.
- **Config:** `PowerLogTask` reads and writes `Config.txt` in `ConfigStep()`; the web server uses `GetConfig()` and `SaveConfig()`. The comment at the top of `Config.cpp` says what to change for a new setting. The password goes with every POST to `/config`; there are no sessions. Never put a password in the code, print it, or serve `Config.txt`.
- **The pages in `data/`** must not contain percent signs other than the `%NAME%` placeholders: the template processor treats them as placeholders (no CSS percentages, no JavaScript modulo). `usage.html` reads both whole logs and adds up the days in the browser, so the board does no work for it. After changing a page, the filesystem image must be uploaded again.
- **Include order** in `defines.h`: `SPIFFS.h` before `SdFat.h`.
- **Names:** `HOSTNAME` is the name that the router sees, `LOCAL_NAME` the address of the web page (without `.local`). On each board they are the same name, `LOCAL_NAME` in lower case: the user wants it that way. Each board has its own.
- **README.md:** the sentences about the isolation from the analog part and about Daylight Savings time were written by the user. Leave them as they are.
- **Time** may be unavailable. Check `TimeIsSet()` before using it; the log writes `unknown`.
- **Wi-Fi networks** are in `Wifi.txt` next to the log, read by `LoadNetworks()` and changed by `ChangeNetwork()` in `Wifi.cpp`; `Wifi.example.txt` shows the format. Never commit a real `Wifi.txt`, print passwords, or serve the file from the web server.
- Library and platform versions are pinned in `platformio.ini`; don't upgrade them without being asked.
- Project code is built with `-Wall -Wextra` and compiles without warnings. Keep it that way.
