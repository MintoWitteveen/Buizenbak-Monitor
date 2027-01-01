#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include <WiFiMulti.h>
#include <time.h>
#include "SPIFFS.h"              // before SdFat.h, else FILE_READ and FILE_WRITE are defined twice
#include "SdFat.h"
#include "ESPAsyncWebServer.h"

//=======================================================================================================================
/*
 * Everything that differs between the boards. platformio.ini sets BOARD_...
 * HOSTNAME         name of the board in the router (no spaces or apostrophes)
 * LOG_IN_FLASH     no SD card: the log and the settings are in the memory of the board (FlashStore.cpp). Also needs
 *                  board_build.partitions in platformio.ini. The SD pins are then only used to copy the files of a card once;
 *                  leave them out for a board that never had a card
 * LOCAL_NAME       the web page is at http://LOCAL_NAME.local/ (lower case, no spaces): the same name as HOSTNAME
 */
#if defined(BOARD_WROOM32)            // ESP32-WROOM-32, the board that is built into the tube amplifier
  #define HOSTNAME            "Buizenbak-Monitor"
  #define LOCAL_NAME          "buizenbak-monitor"
  #define LOG_IN_FLASH
#elif defined(BOARD_TTGO_T1)          // LilyGO TTGO T-Display, without an SD card
  #define HOSTNAME            "Buizenbak-Monitor-MWI"
  #define LOCAL_NAME          "buizenbak-monitor-mwi"
  #define LOG_IN_FLASH
  // Chip select not on GPIO2: that is a boot strapping pin, and the card pulling it high blocked uploads
  #define SD_MISO_PIN         33
  #define SD_MOSI_PIN         26
  #define SD_SCK_PIN          25
  #define SD_CHIP_SELECT_PIN  32
#elif defined(BOARD_TTGO_T8_S2)       // LilyGO TTGO T8 ESP32-S2; its SD card slot is not needed
  #define HOSTNAME            "Buizenbak-Monitor-T8"
  #define LOCAL_NAME          "buizenbak-monitor-t8"
  #define LOG_IN_FLASH
  #define SD_MISO_PIN         13
  #define SD_MOSI_PIN         11
  #define SD_SCK_PIN          12
  #define SD_CHIP_SELECT_PIN  10
  #define SD_POWER_PIN        14      // high: power for the card slot. Without it the slot only works on USB power
#else
  #error "Unknown board: add its settings here and its BOARD_... name in platformio.ini"
#endif
//=======================================================================================================================
#define RESET_BUTTON_PIN      0             // the BOOT button on all boards: clears the password of the config page
#define RESET_BUTTON_MS       10000         // when it is held this long
#define PAGE_TITLE            "Oomsjaak's Buizenbak"  // title of the web page
#define WATCHDOG_STARTUP_S    120           // the same for setup(), which can wait for the Wi-Fi and the time
#define WATCHDOG_TIMEOUT_S    30            // restart the board when loop() hangs this long

//=======================================================================================================================
/*
 * Wifi Stuff. The networks and passwords are in a file with the log, see Wifi.example.txt. They can be changed on the
 * config page. Without a known network the board makes its own, SETUP_NAME, so that the config page can still be opened
 */
#define WIFI_FILE             "Wifi.txt"
#define WIFI_FILE_TIMEOUT     15000   // ms, StartWifi() waits this long for WIFI_FILE (longer than SD_PAUSE_US)
#define WIFI_CONNECT_TIMEOUT  30000   // ms, StartWifi() gives up after this and the board starts without Wi-Fi
#define WIFI_RETRY_INTERVAL   60000   // ms between reconnect attempts while the Wi-Fi is down
#define SETUP_NAME            HOSTNAME "-Setup"
#define SETUP_AFTER           60000   // ms without Wi-Fi before the board makes its own network (at once without any known network)
#define SETUP_ANSWER          3000    // ms that it stays after a network was added on the config page, to send the answer
#define SETUP_TRY             40000   // ms to connect to the networks then; if that fails, it comes back
#define SETUP_STAY            60000   // ms that it stays after the Wi-Fi is back
#define MAX_WIFI_FILE         2048    // bytes read from WIFI_FILE, with a 0 at the end
bool NetworkNames(std::vector<String> *names);    // false when the file can't be read
// Adds a network (or changes its password) or removes it. Returns the error, or nullptr when it is saved
const char *ChangeNetwork(const String &name, const String &password, bool remove);
// Searching for networks, for the config page. CheckWifi() does it, a few seconds after AskScan()
#define MAX_FOUND_NETWORKS    30
struct FoundNetwork {
  String name;
  int    signal;                    // dBm: -50 is strong, -80 is weak
  bool   open;                      // without a password
};
enum ScanState { SCAN_NONE, SCAN_BUSY, SCAN_DONE, SCAN_FAILED };
void AskScan(void);
ScanState ScanResult(std::vector<FoundNetwork> *found);   // the strongest first; only filled for SCAN_DONE
void StartWifi(void);
uint8_t CheckWifi(void);            // call every second: returns 1 when connected, and reconnects when needed
//=======================================================================================================================
/*
 * NTP Stuff. The time server and time zone are in NTP.cpp
 */
#define NTP_SETUP_TIMEOUT     10000   // ms, SetupNTP() gives up after this
void SetTimeZone(void);
uint8_t SetupNTP(void);
bool TimeIsSet(void);               // false until the first NTP time has arrived
void CheckNTP(void);                // call once a minute: asks again while there is no time
//=======================================================================================================================
/*
 * Storage Stuff: the SD card (SdFat.cpp) or the memory of the board (FlashStore.cpp), with the same functions
 */
#ifdef LOG_IN_FLASH
  #define STORAGE_NAME        "memory of the board"
#else
  #define STORAGE_NAME        "SD card"
#endif
#define STORAGE_ERROR         "The " STORAGE_NAME " is missing or not working"
#define RESTART_LOG           "Restarts.txt"  // one line per restart
#define OLD_RESTART_LOG       "OldRestarts.txt"   // RESTART_LOG when it got larger than MAX_RESTART_LOG
#define MAX_RESTART_LOG       4096            // bytes, about 85 restarts
#define STORAGE_RESERVE       32768           // bytes the logs never use, so that everything else keeps working when they are full
#define STORAGE_LOW           131072          // bytes: with less room the web page warns; enough for about 2000 sessions
extern bool SdReady;                // true while the SD card or memory works
extern volatile bool SdPaused;      // true while nothing may use the card: the power can go any moment. Set by PowerLogTask
uint8_t MintoSD(void);              // opens it: returns 1 when it works
uint8_t AppendFile(const char *FileName, const char *Text);
bool OverwriteFile(const char *FileName, const char *Text);
bool DeleteFile(const char *FileName);
bool RenameFile(const char *From, const char *To);
bool FileSize(const char *FileName, uint32_t *Size);    // false when the card doesn't work
int ReadFile(const char *FileName, uint32_t Offset, uint8_t *Buffer, size_t Size);
uint32_t StorageRoom(void);         // bytes left for the logs; at 0 AppendFile() skips its text
uint32_t StorageSpace(void);        // bytes for the logs when there are none; 0: no limit
//=======================================================================================================================
/*
 * Power log Stuff, see PowerLog.cpp. Only its task writes to the storage; the web server reads it
 */
// The same pin on all boards. High (3.3 V max!) while Oomsjaak's Buizenbak is on, low when it is switched off
#define POWER_SENSE_PIN       17
#define POWER_LOG             "PowerLog.txt"
#define OLD_LOG               "OldLog.txt"    // POWER_LOG before the last "new log" on the config page
#define SESSION_FILE          "Session.txt"   // the OFF line for a session that ends without one
void StartPowerLog(void);
bool DeviceOnTime(uint32_t *seconds);   // true while Oomsjaak's Buizenbak is on; seconds = time on in this session
// Total runtime of the KT120's and of the pickup element; false while the log has not been read yet
bool TotalRuntime(uint32_t *tubeSeconds, uint32_t *pickupSeconds);
const char *RestartReason(void);    // why the board (re)started
//=======================================================================================================================
/*
 * Config Stuff, see Config.cpp: the settings on the config page, stored next to the log
 */
#define CONFIG_FILE           "Config.txt"
#define MAX_START_HOURS       100000
#define MAX_LOG_LINES         200
struct Config {
  uint32_t tubeStartHours = 0;      // hours the KT120's had already run before the first line in POWER_LOG
  uint32_t pickupStartHours = 0;    // the same for the pickup element
  char     pickupName[81] = "Benz Micro Ace Medium";    // in UTF-8: an accented letter takes 2 bytes
  uint32_t logLines = 20;           // rows of the log table on the web page
  char     password[64] = "";       // of the config page; empty: not chosen yet
  bool     newLog = false;          // busy starting a new log: POWER_LOG still has to be renamed
  char     setupPassword[16] = "";  // of the network SETUP_NAME; the board makes one up at its first start
};
bool GetConfig(Config *config);         // false while CONFIG_FILE has not been read yet
bool SaveConfig(const Config &config);  // for the web server: waits until it is on the card, false when that failed
bool SaveNetworks(const char *text);    // the same for the whole text of WIFI_FILE
// Renames POWER_LOG to OLD_LOG. The hours in it go to the start hours, but new tubes or a new pickup element start at 0
bool StartNewLog(bool newTubes, bool newPickup);
void ReloadConfig(void);                // the next two are only for PowerLogTask
bool ConfigStep(bool totalKnown, uint32_t loggedSeconds);   // true when POWER_LOG has been renamed
//=======================================================================================================================
/*
 * WebServer Stuff. The web pages are data/index.html and data/config.html: send them to the board with "Upload Filesystem Image"
 */
#define Html                  "/index.html"
#define ConfigHtml            "/config.html"
#define UsageHtml             "/usage.html"
extern AsyncWebServer server;
void SetupServerONs(void);
extern String Str_Datetime;         // shown on the web page, updated every second
// The web server runs in its own task: hold this lock (short!) when writing or reading the strings it shows
extern SemaphoreHandle_t ValuesLock;
#define LOCK_VALUES()         xSemaphoreTake(ValuesLock, portMAX_DELAY)
#define UNLOCK_VALUES()       xSemaphoreGive(ValuesLock)
