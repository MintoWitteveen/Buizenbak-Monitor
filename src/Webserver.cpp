#include "defines.h"

AsyncWebServer server(80);

#ifndef COMPILED_AT                         // normally set by build_time.py
  #define COMPILED_AT __DATE__ " " __TIME__
#endif

/*
 * Returns a copy of a value string, taken under ValuesLock: loop() changes these strings while the
 * web server task reads them, and reading one halfway a change can send garbage or crash the board.
 */
static String CopyValue(const String &value)
{
  LOCK_VALUES();
  String copy = value;
  UNLOCK_VALUES();
  return copy;
}

// Replaces the %...% placeholders in the web page
static String processor(const String &var)
{
  if (var == "NAME")
    return PAGE_TITLE;
  if (var == "DATETIME")
    return CopyValue(Str_Datetime);
  if (var == "COMPILED")
    return COMPILED_AT;
  return String();
}

// Sends POWER_LOG from the SD card, piece by piece so a large file fits
static void SendLog(AsyncWebServerRequest *request, bool download)
{
  if (!SdReady) {
    request->send(503, "text/plain", "No SD card");
    return;
  }
  if (!FileOnCard(POWER_LOG)) {
    request->send(404, "text/plain", "Nothing logged yet");
    return;
  }
  AsyncWebServerResponse *response = request->beginChunkedResponse("text/plain",
    [](uint8_t *buffer, size_t maxLen, size_t index) -> size_t {
      return ReadFile(POWER_LOG, index, buffer, maxLen);
    });
  if (download)
    response->addHeader("Content-Disposition", "attachment; filename=\"" POWER_LOG "\"");
  response->addHeader("Cache-Control", "no-store");
  request->send(response);
}

void SetupServerONs(void)
{
  server.on("/log", HTTP_GET, [](AsyncWebServerRequest *request) { SendLog(request, false); });
  server.on("/download", HTTP_GET, [](AsyncWebServerRequest *request) { SendLog(request, true); });
  // All values in one request, used by the web page: {"datetime":"..","on":true,"seconds":0}
  server.on("/data", HTTP_GET, [](AsyncWebServerRequest *request) {
    uint32_t seconds;
    bool on = DeviceOnTime(&seconds);
    String json = String("{\"datetime\":\"") + CopyValue(Str_Datetime) +
                  "\",\"on\":" + (on ? "true" : "false") + ",\"seconds\":" + seconds + "}";
    request->send(200, "application/json", json);
  });
  server.on("/DSCN8223.jpg", HTTP_GET, [](AsyncWebServerRequest *request) {
    request->send(SPIFFS, "/DSCN8223.jpg", "image/jpeg");
  });
  // Route for root / web page
  server.on("/", HTTP_GET, [](AsyncWebServerRequest *request) {
    request->send(SPIFFS, Html, String(), false, processor);
  });
}
