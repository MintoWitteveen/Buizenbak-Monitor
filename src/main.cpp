#include "defines.h"
#include <esp_task_wdt.h>
#include <ESPmDNS.h>

String Str_Datetime;              // see defines.h
SemaphoreHandle_t ValuesLock;     // guards the strings above, created at the start of setup()

void setup() {
  Serial.begin(115200);
  StartPowerLog();                        // first: Oomsjaak's Buizenbak can be switched off while the Wi-Fi is still starting
  ValuesLock = xSemaphoreCreateMutex();   // before the web server starts
  Serial.println("\r\nStarting " HOSTNAME);
  Serial.printf("Reset reason: %s\r\n", RestartReason());

  // false: don't format on an error. That stops all tasks, the power log too, and wouldn't bring the web page back
  if (!SPIFFS.begin(false))
    Serial.println("Can't open SPIFFS, so no web page: run 'Upload Filesystem Image'");
  else if (!SPIFFS.exists(Html))    // SPIFFS.open() can't be used for this, it returns true for a missing file
    Serial.println("Html file not found in SPIFFS, run 'Upload Filesystem Image'");

  StartWifi();
  SetupNTP();
  SetupServerONs();
  server.begin();
  // Announces the name on the network (mDNS). Also works when the Wi-Fi only comes up later
  if (MDNS.begin(LOCAL_NAME)) {
    MDNS.addService("http", "tcp", 80);
    Serial.println("Web page: http://" LOCAL_NAME ".local/");
  } else {
    Serial.println("Can't announce " LOCAL_NAME ".local, use the IP address");
  }

  esp_task_wdt_init(WATCHDOG_TIMEOUT_S, true);    // last, so a slow start can't trigger it
  enableLoopWDT();                                // loop() is now watched: restart if it hangs
}

void loop() {
  static int oldsecond = -1, oldminute = -1;

  time_t rawtime = time(nullptr);     // UTC, kept up to date in the background
  struct tm now;
  localtime_r(&rawtime, &now);        // local time, summer/winter time included

  if (oldsecond != now.tm_sec) {      // things to do every second
    oldsecond = now.tm_sec;

    bool wifiOk = CheckWifi();
    char text[32] = "Waiting for time...";
    if (TimeIsSet())
      strftime(text, sizeof(text), "%Y-%m-%d  %H:%M:%S", &now);
    LOCK_VALUES();
    Str_Datetime = text;
    UNLOCK_VALUES();
    Serial.printf("%s  %s\r\n", text, wifiOk ? "WiFi OK" : "no WiFi");
  }

  if (oldminute != now.tm_min) {      // things to do every minute
    oldminute = now.tm_min;
    CheckNTP();
    if (WiFi.status() == WL_CONNECTED)
      Serial.printf("Connected to %s, IP %s\r\n", WiFi.SSID().c_str(), WiFi.localIP().toString().c_str());
  }
}
