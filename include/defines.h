#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include <WiFiMulti.h>
#include <time.h>
#include "SPIFFS.h"              // before SdFat.h, else FILE_READ and FILE_WRITE are defined twice
#include "SdFat.h"
#include "ESPAsyncWebServer.h"

#define HOSTNAME              "Buizenbak-Monitor"   // name of this board on the network (no spaces or apostrophes)
#define LOCAL_NAME            "buizenbak"   // the web page is at http://buizenbak.local/ (lower case, no spaces)
#define PAGE_TITLE            "Oomsjaak's Buizenbak"  // title of the web page
#define WATCHDOG_TIMEOUT_S    30            // restart the board when loop() hangs this long

//=======================================================================================================================
/*
 * Wifi Stuff. The networks and passwords are in a file on the SD card, see Wifi.example.txt
 */
#define WIFI_FILE             "Wifi.txt"
#define WIFI_FILE_TIMEOUT     5000    // ms, StartWifi() waits this long for the SD card with WIFI_FILE
#define WIFI_CONNECT_TIMEOUT  30000   // ms, StartWifi() gives up after this and the board starts without Wi-Fi
#define WIFI_RETRY_INTERVAL   60000   // ms between reconnect attempts while the Wi-Fi is down
void StartWifi(void);
uint8_t CheckWifi(void);            // call every second: returns 1 when connected, and reconnects when needed
//=======================================================================================================================
/*
 * NTP Stuff. The time server and time zone are in NTP.cpp
 */
#define NTP_SETUP_TIMEOUT     10000   // ms, SetupNTP() gives up after this
uint8_t SetupNTP(void);
bool TimeIsSet(void);               // false until the first NTP time has arrived
void CheckNTP(void);                // call once a minute: asks again while there is no time
//=======================================================================================================================
/*
 * SD card Stuff. The pins are in SdFat.cpp
 */
#define RESTART_LOG           "Restarts.txt"  // one line per restart
extern bool SdReady;                // true while the SD card works
uint8_t MintoSD(void);              // opens the card: returns 1 when it works
uint8_t AppendFile(const char *FileName, const char *Text);
bool OverwriteFile(const char *FileName, const char *Text);
bool DeleteFile(const char *FileName);
bool FileSize(const char *FileName, uint32_t *Size);    // false when the card doesn't work
int ReadFile(const char *FileName, uint32_t Offset, uint8_t *Buffer, size_t Size);
//=======================================================================================================================
/*
 * Power log Stuff, see PowerLog.cpp. Only its task writes to the SD card; the web server reads it
 */
#define POWER_SENSE_PIN       27              // high (3.3 V max!) while Oomsjaak's Buizenbak is on, low when it is switched off
#define POWER_LOG             "PowerLog.txt"
#define SESSION_FILE          "Session.txt"   // the OFF line for a session that ends without one
void StartPowerLog(void);
bool DeviceOnTime(uint32_t *seconds);   // true while Oomsjaak's Buizenbak is on; seconds = time on in this session
bool TubeRuntime(uint32_t *seconds);    // total runtime of the KT120's; false while the log has not been read yet
const char *RestartReason(void);    // why the board (re)started
//=======================================================================================================================
/*
 * Config Stuff, see Config.cpp: the settings on the config page, stored on the SD card
 */
#define CONFIG_FILE           "Config.txt"
#define MAX_TUBE_START_HOURS  100000
#define MAX_LOG_LINES         200
struct Config {
  uint32_t tubeStartHours = 0;      // hours the KT120's had already run before the first line in POWER_LOG
  uint32_t logLines = 20;           // rows of the log table on the web page
  char     password[64] = "";       // of the config page; empty: not chosen yet
};
bool GetConfig(Config *config);         // false while CONFIG_FILE has not been read yet
bool SaveConfig(const Config &config);  // for the web server: waits until it is on the card, false when that failed
void ReloadConfig(void);                // the next two are only for PowerLogTask
void ConfigStep(void);
//=======================================================================================================================
/*
 * WebServer Stuff. The web pages are data/index.html and data/config.html: send them to the board with "Upload Filesystem Image"
 */
#define Html                  "/index.html"
#define ConfigHtml            "/config.html"
extern AsyncWebServer server;
void SetupServerONs(void);
extern String Str_Datetime;         // shown on the web page, updated every second
// The web server runs in its own task: hold this lock (short!) when writing or reading the strings it shows
extern SemaphoreHandle_t ValuesLock;
#define LOCK_VALUES()         xSemaphoreTake(ValuesLock, portMAX_DELAY)
#define UNLOCK_VALUES()       xSemaphoreGive(ValuesLock)
