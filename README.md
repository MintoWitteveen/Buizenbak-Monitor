# Buizenbak-Monitor

An ESP32 board that logs when Oomsjaak's Buizenbak is switched on, when it is switched off, and how long it was on. The log is kept in the memory of the board and can be viewed and downloaded from a web page served by the board.

**Note that this digital device DOES NOT connect to or even impact the analog (sound) part of the Buizenbak, it is completely isolated from that.**

## How it works

Oomsjaak's Buizenbak powers the board. When Oomsjaak's Buizenbak is switched off, the board stays powered for a few seconds, while a separate signal on an input pin goes low at once. The board uses those seconds to write the `OFF` line.

After that it leaves the log alone for 10 seconds, so that it isn't writing while the power goes away. It does the same when it starts while the signal is low. If the board keeps its power, it then carries on; when Oomsjaak's Buizenbak is switched on again, it does so at once. During those seconds the web page keeps showing the old table, and the log can't be downloaded.

The date and time come from the internet (NTP), in the Europe/Amsterdam time zone. Adjustment for Daylight Savings time is done automatically.

The board asks for the time when it starts and then every 3 hours. In between, its clock should drift only a fraction of a second.

## Hardware

- One of these boards:
  - ESP32-WROOM-32 with 4 MB flash: the one that is built into Oomsjaak's Buizenbak
  - LilyGO TTGO T8 ESP32-S2 V1.1
  - LilyGO TTGO T-Display ESP32; its display is not used
- A power supply that keeps the board running for a few seconds after Oomsjaak's Buizenbak is switched off

| | ESP32-WROOM-32 | T8 ESP32-S2 | T-Display |
|---|---|---|---|
| Name in PlatformIO | `Buizenbak-Monitor` | `ttgo-t8-s2` | `ttgo-t1` |
| Web page | `http://buizenbak-monitor.local/` | `http://buizenbak-monitor-t8.local/` | `http://buizenbak-monitor-mwi.local/` |
| USB port | `COM18` | `COM20` | `COM5` |
| **Power signal from Oomsjaak's Buizenbak (high = on, low = off)** | **GPIO17** | **GPIO17** | **GPIO17** |

Besides the power supply, only the power signal has to be connected.

**The power signal pin accepts 3.3 V at most.** Use a voltage divider for a 5 V or 12 V signal, and connect the grounds of Oomsjaak's Buizenbak and the board.

## Installation

You need [PlatformIO](https://platformio.org/) (for example the VS Code extension).

1. In `platformio.ini`, set `upload_port` and `monitor_port` of your board to the right port.
2. Optional: put a picture of 250 x 188 pixels in the `data` folder as `buizenbak.jpg`. The original photo is not in this repository; without a picture the page shows a text in its place.
3. Upload the web pages and the picture: **Upload Filesystem Image**, or `pio run -e Buizenbak-Monitor -t uploadfs` (for another board, use its name from the table above).
4. Upload the program: **Upload**, or `pio run -e Buizenbak-Monitor -t upload`.
5. Open the web page of the board (see the table above). If your device can't find that name, use the IP address: the serial monitor (115200 baud) shows it.
6. If the board has no Wi-Fi network yet, connect to [its own network](#wi-fi-networks) and open `http://192.168.4.1/`.
7. Click **Config** and choose a password for the [config page](#config-page).

Set the hours the KT120 tubes and the pickup element had already run, and the name of the pickup element, on the [config page](#config-page).

After fitting new tubes or a new pickup element:

1. Open the config page, tick the new part under **New log** and click **Start a new log**.
2. The new part starts at 0 hours; the other one keeps its total, rounded to whole hours. The time that the board has been on in the current session counts for the new part.

## Web page

Open `http://buizenbak-monitor.local/` (ESP32-WROOM-32), `http://buizenbak-monitor-t8.local/` (T8) or `http://buizenbak-monitor-mwi.local/` (T-Display) on a device in the same network as the board. Each board has its own log and settings. Some devices, such as older Android phones, can't find `.local` names: use `http://<IP address of the board>/` there. The names are set with `LOCAL_NAME` in `include/defines.h`.

The page shows:

- a picture of Oomsjaak's Buizenbak, its birthdate, its age and a line in Russian about the warm sound of a tube amplifier
- the current date and time
- how long Oomsjaak's Buizenbak has been on in this session, or that it is off
- the total runtime of the KT120 tubes in whole hours: all on-times in the log, plus the current session, plus the hours they had already run before the log started
- the total runtime of the pickup element, below it, counted in the same way with its own starting hours
- the last entries of the log as a table (20, or the number set on the config page), newest first; it refreshes by itself
- the size of the log and of the previous log, if there is one, and how full the memory is with both
- **Usage per day**: opens a page with a bar graph of the [usage per day](#usage-per-day)
- **Download log**: saves `PowerLog.txt` to your computer
- **Config**: opens the config page

| Address | Returns |
|---|---|
| `/` | the web page |
| `/data` | date and time, on/off state, seconds on, total runtime of the tubes and of the pickup element in seconds, name of the pickup element, number of log lines shown, size of the log and of the previous log, room left for it and the warning when that is almost gone, as JSON |
| `/log` | the last part of the log (enough for the table) as plain text |
| `/download` | the whole log as a file download |
| `/oldlog` | the previous log, from before the last **Start a new log**, as a file download |
| `/config` | the config page |
| `/usage` | the page with the usage per day |

If the memory with the log doesn't work, the page says so below the table. If that happens during a download, the download is broken off, so an incomplete file never looks complete.

The main page and the usage per day have no password: anyone on the same network can open them.

### Usage per day

This page has a bar for each day, with the hours that Oomsjaak's Buizenbak was on. The buttons choose the last week (7 days), the last month (30 days) or the last year (365 days), each including today. Point at a day or tap it to see its exact time. On a phone, the graph of a year can be moved sideways.

A session that goes on after midnight is divided over both days. The current session is included, and so is the previous log. Sessions for which the board didn't know the date can't be put in the graph; the page tells how much time that was.

### Config page

The config page has a password. You choose it (4 to 32 characters) the first time you open the page, so do that right after installing: until then, anyone on the same network can choose it. After a wrong password the page waits 2 seconds.

You can set:

- the hours the KT120 tubes had been on before the logging started (0 to 100,000)
- the name of the pickup element (up to 40 characters; Benz Micro Ace Medium until you change it)
- the hours the pickup element had been on before the logging started (0 to 100,000)
- the number of log lines shown on the main page (1 to 200); one line is one time switched on and off

A change works at once and is kept when the power is off.

You can also:

- search for, add and remove Wi-Fi networks; the page shows their names, not their passwords
- see the name and the password of [the board's own network](#wi-fi-networks): write them down
- start a new log; the previous one can be downloaded until you do this again

Forgot the password? Hold the BOOT button on the board for 10 seconds while it is running, and choose a new one on the config page. The log and the other settings stay as they are. Do it right away: until then, anyone on the same network can choose one. The password travels over your network unencrypted and is stored unencrypted on the board, so don't use one that you use elsewhere.

### Wi-Fi networks

Add your networks on the config page: the name and the password, or only the name for a network without a password. **Search for networks** lists the networks that the board can receive, the strongest first; choose one, or type the name yourself, for example for a hidden network. The board only works with 2.4 GHz, so a network that is only on 5 GHz is not in the list. The board connects to the strongest one that it knows. A name has at most 31 characters and can't contain a comma or start with `#`; a password has 8 to 64 characters. There is room for about 2 KB of names and passwords in total.

If the board knows no network, or can't reach one for a minute, it makes its own: `Buizenbak-Monitor-Setup` (ESP32-WROOM-32), `Buizenbak-Monitor-T8-Setup` (T8) or `Buizenbak-Monitor-MWI-Setup` (T-Display). Connect to it and open `http://192.168.4.1/config`. The board makes up the password at its first start; it is on the config page, and on the serial monitor when that network starts. The network stops a minute after the normal Wi-Fi is back. After you add a network this way, it stops at once and the board tries to connect; if that fails, it comes back within a minute.

The page doesn't show the passwords of your networks, but they are stored unencrypted: anyone who has the board can read them out over USB.

## Storage

The log, the settings and the Wi-Fi networks are in the memory of the board itself, in a separate part of 1.25 MB: enough for about 20,000 sessions, in the log and the previous log together. When that is almost full, the web page shows a warning: download the logs and start a new one. If it gets completely full, nothing more is logged until you do. That part uses LittleFS, which is made to survive a power cut. Uploading the program or the web pages doesn't touch it, but erasing the whole flash memory does.

If the board breaks, the log is gone, so click **Download log** now and then to keep a copy.

### Log files

`PowerLog.txt`, the file that you download, has one line per event: date, time, `ON` or `OFF`, and for `OFF` the time Oomsjaak's Buizenbak was on (hours:minutes:seconds).

```
2026-12-26,20:15:03,ON
2026-12-26,22:47:41,OFF,02:32:38
```

If the board stops without writing an `OFF` line, it adds one at the next start with `estimated` behind it. The real time can be up to about a minute later:

```
2026-12-27,22:38:05,OFF,00:31:24,estimated
```

For this the board saves the time on every minute while Oomsjaak's Buizenbak is on.

`OldLog.txt` is the log from before the last **Start a new log**.

If writing fails, the board tries again every minute. While an `OFF` line is waiting to be written it tries every 0.1 seconds, because the power is about to go.

## Limitations

- When the power comes on unevenly, for example with a USB plug that makes poor contact, the board can lock up before its program starts. It then logs nothing. Press the reset button, or switch the power off for 10 seconds.
- The board has no battery-backed clock. Without Wi-Fi, or when Oomsjaak's Buizenbak is switched off before the time has been received, date and time are logged as `unknown`. The time Oomsjaak's Buizenbak was on is still recorded.
- If the board restarts while Oomsjaak's Buizenbak stays on, a second `ON` line is written and the time on counts from that restart. The session before it gets an estimated `OFF` line. Without one, for example because it could not be written, the table shows "not recorded". Uploading a new program or web page also restarts the board.
