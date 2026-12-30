# Buizenbak-Monitor

An ESP32 board that logs when Oomsjaak's Buizenbak is switched on, when it is switched off, and how long it was on. The log is kept on an SD card or in the memory of the board, and can be viewed and downloaded from a web page served by the board.

**Note that this digital device DOES NOT connect to or even impact the analog (sound) part of the Buizenbak, it is completely isolated from that.**

## How it works

Oomsjaak's Buizenbak powers the board. When Oomsjaak's Buizenbak is switched off, the board stays powered for a few seconds, while a separate signal on an input pin goes low at once. The board uses those seconds to write the `OFF` line.

After that it leaves the SD card or memory alone for 10 seconds, because losing power during a write can damage an SD card. It does the same when it starts while the signal is low. If the board keeps its power, it then carries on; when Oomsjaak's Buizenbak is switched on again, it does so at once. During those seconds the web page keeps showing the old table, and the log can't be downloaded.

The date and time come from the internet (NTP), in the Europe/Amsterdam time zone. Adjustment for Daylight Savings time is done automatically.

The board asks for the time when it starts and then every 3 hours. In between, its clock should drift only a fraction of a second.

## Hardware

- One of these boards:
  - LilyGO TTGO T8 ESP32-S2 V1.1, which has an SD card slot on the board
  - LilyGO TTGO T-Display ESP32, without an SD card: everything is in the memory of the board (see [Without an SD card](#without-an-sd-card)). Its display is not used
- A power supply that keeps the board running for a few seconds after Oomsjaak's Buizenbak is switched off

| | T8 ESP32-S2 | T-Display |
|---|---|---|
| Name in PlatformIO | `ttgo-t8-s2` | `ttgo-t1` |
| Web page | `http://buizenbak.local/` | `http://buizenbakmwi.local/` |
| USB port | `COM17` | `COM5` |
| **Power signal from Oomsjaak's Buizenbak (high = on, low = off)** | **GPIO17** | **GPIO17** |
| SD MISO | 13 (on the board) | 33 (only to copy a card) |
| SD MOSI | 11 (on the board) | 26 (only to copy a card) |
| SD SCK | 12 (on the board) | 25 (only to copy a card) |
| SD CS | 10 (on the board) | 32 (only to copy a card) |

On the T8 only the power signal has to be connected. The program also switches on GPIO14, which powers the SD card slot when the board isn't powered over USB.

**The power signal pin accepts 3.3 V at most.** Use a voltage divider for a 5 V or 12 V signal, and connect the grounds of Oomsjaak's Buizenbak and the board.

The SD card must be formatted as FAT or exFAT.

## Installation

You need [PlatformIO](https://platformio.org/) (for example the VS Code extension).

1. Copy `Wifi.example.txt` to the SD card as `Wifi.txt` and fill in your Wi-Fi networks (see [Wi-Fi networks](#wi-fi-networks)). Put the card in the board. Without an SD card, skip this step and add the networks on the config page at the end.
2. In `platformio.ini`, set `upload_port` and `monitor_port` of your board to the right port.
3. Optional: put a picture of 250 x 188 pixels in the `data` folder as `buizenbak.jpg`. The original photo is not in this repository; without a picture the page shows a text in its place.
4. Upload the web pages and the picture: **Upload Filesystem Image**, or `pio run -e ttgo-t8-s2 -t uploadfs` (for the T-Display: `-e ttgo-t1`).
5. Upload the program: **Upload**, or `pio run -e ttgo-t8-s2 -t upload`.
6. Open the web page of the board (see the table above). If your device can't find that name, use the IP address: the serial monitor (115200 baud) shows it.
7. If the board has no Wi-Fi network yet, connect to [its own network](#wi-fi-networks) and open `http://192.168.4.1/`.
8. Click **Config** and choose a password for the [config page](#config-page).

Set the hours the KT120 tubes and the pickup element had already run, and the name of the pickup element, on the [config page](#config-page).

After fitting new tubes or a new pickup element:

1. Open the config page, tick the new part under **New log** and click **Start a new log**.
2. The new part starts at 0 hours; the other one keeps its total, rounded to whole hours. The time that the board has been on in the current session counts for the new part.

## Web page

Open `http://buizenbak.local/` (T8) or `http://buizenbakmwi.local/` (T-Display) on a device in the same network as the board. Each board has its own log and settings. Some devices, such as older Android phones, can't find `.local` names: use `http://<IP address of the board>/` there. The names are set with `LOCAL_NAME` in `include/defines.h`.

The page shows:

- a picture of Oomsjaak's Buizenbak, its birthdate, its age and a line in Russian about the warm sound of a tube amplifier
- the current date and time
- how long Oomsjaak's Buizenbak has been on in this session, or that it is off
- the total runtime of the KT120 tubes in whole hours: all on-times in the log, plus the current session, plus the hours they had already run before the log started
- the total runtime of the pickup element, below it, counted in the same way with its own starting hours
- the last entries of the log as a table (20, or the number set on the config page), newest first; it refreshes by itself
- **Download log**: saves `PowerLog.txt` to your computer
- **Config**: opens the config page

| Address | Returns |
|---|---|
| `/` | the web page |
| `/data` | date and time, on/off state, seconds on, total runtime of the tubes and of the pickup element in seconds, name of the pickup element and number of log lines shown, as JSON |
| `/log` | the last part of the log (enough for the table) as plain text |
| `/download` | the whole log as a file download |
| `/oldlog` | the previous log, from before the last **Start a new log**, as a file download |
| `/config` | the config page |

If the SD card or memory doesn't work, the page says so below the table. If the card fails during a download, the download is broken off, so an incomplete file never looks complete.

The main page has no password: anyone on the same network can open it.

### Config page

The config page has a password. You choose it (4 to 32 characters) the first time you open the page, so do that right after installing: until then, anyone on the same network can choose it. After a wrong password the page waits 2 seconds.

You can set:

- the hours the KT120 tubes had been on before the logging started (0 to 100,000)
- the name of the pickup element (up to 40 characters; Benz Micro Ace Medium until you change it)
- the hours the pickup element had been on before the logging started (0 to 100,000)
- the number of log lines shown on the main page (1 to 200); one line is one time switched on and off

A change works at once and is stored in `Config.txt`.

You can also:

- add and remove Wi-Fi networks; the page shows their names, not their passwords
- see the name and the password of [the board's own network](#wi-fi-networks): write them down
- start a new log; the previous one can be downloaded until you do this again

Forgot the password? Hold the BOOT button on the board for 10 seconds while it is running, and choose a new one on the config page. The log and the other settings stay as they are. Do it right away: until then, anyone on the same network can choose one. (With an SD card you can also remove the `password=` line from `Config.txt`.) The password travels over your network unencrypted and is readable on the card, so don't use one that you use elsewhere.

## Without an SD card

A board with `LOG_IN_FLASH` in `include/defines.h` (the T-Display) keeps the files below in its own memory, in a separate part of 1.25 MB: enough for well over 10,000 sessions. That part uses LittleFS, which is made to survive a power cut, and it isn't touched by uploading the program or the web pages. Erasing the whole flash memory does remove it.

You can't take the files out as with a card, so click **Download log** now and then to keep a copy.

To move from an SD card: at its first start the board copies the log, the settings and the networks from a card on the SD pins, if there is one. It only reads the card.

## Files on the SD card or in the memory

### Wi-Fi networks

`Wifi.txt` has one line per network: the name, a comma and the password. The board connects to the strongest one.

```
# lines that start with # are ignored
MyNetwork,MyPassword
OtherNetwork,OtherPassword
```

A name can't contain a comma or start with `#`; a password can contain any character. Spaces around the name and the password are ignored. For a network without a password, write only the name.

You can also add and remove networks on the config page, which changes this file and works at once. After changing the file itself, restart the board.

If the board knows no network, or can't reach one for 5 minutes, it makes its own: `Buizenbak-Monitor-Setup` (T8) or `Buizenbak-Monitor-MWI-Setup` (T-Display). Connect to it and open `http://192.168.4.1/config`. The board makes up the password at its first start; it is on the config page, and on the serial monitor when that network starts. The network stops a minute after the normal Wi-Fi is back.

A name can have at most 31 characters and a password at most 64. The board reads only the first 2 KB of the file.

Keep a copy of the file somewhere safe: the passwords are not in the program, so without it you have to type them again when the card breaks.

The passwords are readable for anyone who has the card. The web page doesn't show them.

### Settings

`Config.txt` holds the settings of the config page, one per line. The board reads it when it starts. Without the file the hours are 0, the pickup element is called Benz Micro Ace Medium, the page shows 20 log lines and no password is set.

```
tube_start_hours=250
pickup_start_hours=100
pickup_name=Benz Micro Ace Medium
log_lines=20
password=MyPagePassword
setup_password=MadeUpByTheBoard
```

Saving on the config page writes the whole file again, so your own notes in it are lost.

### Log files

`PowerLog.txt` has one line per event: date, time, `ON` or `OFF`, and for `OFF` the time Oomsjaak's Buizenbak was on (hours:minutes:seconds).

```
2026-12-26,20:15:03,ON
2026-12-26,22:47:41,OFF,02:32:38
```

If the board stops without writing an `OFF` line, it adds one at the next start with `estimated` behind it. The real time can be up to about a minute later:

```
2026-12-27,22:38:05,OFF,00:31:24,estimated
```

For this the board keeps `Session.txt` up to date every minute while Oomsjaak's Buizenbak is on. Leave that file alone; the board removes it by itself.

`OldLog.txt` is the log from before the last **Start a new log**.

`Restarts.txt` has one line for each start of the board, with the reason (power on, crash, watchdog, brownout and so on). It is written once the time has been received, so a start without network time is not listed.

If the card doesn't work, the board tries it again every minute. While an `OFF` line is waiting to be written it tries every 0.1 seconds, because the power is about to go.

## Limitations

- When the power comes on unevenly, for example with a USB plug that makes poor contact, the board can lock up before its program starts. It then logs nothing. Press the reset button, or switch the power off for 10 seconds.
- The Wi-Fi networks and settings are next to the log. When a board with an SD card starts without a working card, it has no Wi-Fi, so no web page and no time either.
- The board has no battery-backed clock. Without Wi-Fi, or when Oomsjaak's Buizenbak is switched off before the time has been received, date and time are logged as `unknown`. The time Oomsjaak's Buizenbak was on is still recorded.
- If the board restarts while Oomsjaak's Buizenbak stays on, a second `ON` line is written and the time on counts from that restart. The session before it gets an estimated `OFF` line. Without one, for example because the SD card was missing, the table shows "not recorded". Uploading a new program or web page also restarts the board.
