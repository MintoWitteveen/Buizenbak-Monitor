# CLAUDE.md

ESP32 (Arduino framework, PlatformIO) firmware that logs when Oomsjaak's Buizenbak is switched on and off. See README.md for wiring, the log format and the web page.

## Commands

```
pio run                 # build the firmware
pio run -t buildfs      # build the filesystem image (data/)
pio run -t upload       # upload the firmware
pio run -t uploadfs     # upload the web page
pio device monitor      # serial monitor, 115200 baud
```

If `pio` is not on the PATH: `~/.platformio/penv/Scripts/pio.exe`.

There are no automated tests. Check a change by building it; behaviour can only be checked on the board.

`upload_port` and `monitor_port` in `platformio.ini` are placeholders (`SET_COM_PORT`). Don't upload without knowing the port: other boards may be connected to this PC.

## Layout

| File | Contents |
|---|---|
| `src/main.cpp` | setup and loop, watchdog |
| `src/PowerLog.cpp` | the task that watches the power signal and writes the log |
| `src/SdFat.cpp` | SD card access and SD pins |
| `src/Webserver.cpp` | HTTP routes and page placeholders |
| `src/Wifi.cpp`, `src/NTP.cpp` | Wi-Fi and time |
| `include/defines.h` | settings and all shared declarations |
| `data/index.html` | the web page (SPIFFS) |
| `build_time.py` | defines `COMPILED_AT` |

## Rules

- **Power-off logging comes first.** The board only has a few seconds of power after the signal goes low. `PowerLogTask` runs at a higher priority than `loop()` and starts first in `setup()`. Don't add anything that can delay it.
- **SD card:** only `PowerLogTask` writes. All card access goes through the functions in `SdFat.cpp`, which hold the SD lock; don't use `sd` or `SdFile` elsewhere. Keep each locked operation short.
- **Web server** handlers run in their own task. Read shared strings under `LOCK_VALUES()`.
- **`data/index.html`** must not contain percent signs other than the `%NAME%` placeholders: the template processor treats them as placeholders (no CSS percentages, no JavaScript modulo). After changing it, the filesystem image must be uploaded again.
- **Include order** in `defines.h`: `SPIFFS.h` before `SdFat.h`.
- **Time** may be unavailable. Check `TimeIsSet()` before using it; the log writes `unknown`.
- `include/secrets.h` holds Wi-Fi passwords. It is in `.gitignore`: never commit it or print its contents.
- Library and platform versions are pinned in `platformio.ini`; don't upgrade them without being asked.
- Project code is built with `-Wall -Wextra` and compiles without warnings. Keep it that way.
