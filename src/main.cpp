#include "defines.h"
#include <esp_task_wdt.h>
#include <ESPmDNS.h>

String Str_Datetime;              // see defines.h
SemaphoreHandle_t ValuesLock;     // guards the strings above, created at the start of setup()

// Clears the password of the config page when the BOOT button is held, for when it has been forgotten
static void CheckResetButton(void) {
  static bool pressed = false;
  static uint32_t since = 0;
  bool low = digitalRead(RESET_BUTTON_PIN) == LOW;
  if (!low || !pressed) {               // an upload over USB also makes this pin low for a moment
    pressed = low;
    since = millis();
    return;
  }
  if (millis() - since < RESET_BUTTON_MS)
    return;
  since = millis();
  Config config;
  if (!GetConfig(&config) || config.password[0] == 0)
    return;
  config.password[0] = 0;
  Serial.println(SaveConfig(config) ? "Password of the config page cleared: choose a new one on that page"
                                    : "Could not clear the password of the config page");
}

void setup() {
  Serial.begin(115200);
  pinMode(RESET_BUTTON_PIN, INPUT_PULLUP);
  esp_task_wdt_init(WATCHDOG_STARTUP_S, true);    // restart when setup() hangs, also when PowerLogTask blocks it
  enableLoopWDT();
  SetTimeZone();                          // the power log writes local time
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

  esp_task_wdt_reset();
  esp_task_wdt_init(WATCHDOG_TIMEOUT_S, true);    // from here on loop() is watched, with a shorter time
}

// Writes to the serial monitor whether Oomsjaak's Buizenbak is on, for how long, and the runtime of the tubes and the pickup element
static void PrintStatus(void) {
  uint32_t on, tubes, pickup;
  Config config;
  GetConfig(&config);
  if (DeviceOnTime(&on))
    Serial.printf("Oomsjaak's Buizenbak is on for %02u:%02u:%02u\r\n",
                  (unsigned)(on / 3600), (unsigned)(on / 60 % 60), (unsigned)(on % 60));
  else
    Serial.println("Oomsjaak's Buizenbak is off");
  if (TotalRuntime(&tubes, &pickup)) {
    Serial.printf("Total runtime of the KT120 tubes is %u hours\r\n", (unsigned)(tubes / 3600));
    Serial.printf("Total runtime of the %s is %u hours\r\n", config.pickupName, (unsigned)(pickup / 3600));
  } else {
    Serial.println("The total runtimes are not known yet: the log has not been read");
  }
}

void loop() {
  static int oldsecond = -1, oldminute = -1;

  CheckResetButton();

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
    PrintStatus();
  }
}
