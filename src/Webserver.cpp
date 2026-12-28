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

#define LOG_TAIL 2048     // bytes for the table: more than the 20 entries (at most 72 bytes each) the web page shows

/*
 * Sends POWER_LOG from the SD card, piece by piece so a large file fits. The whole file as a download, otherwise only
 * the end. That can start halfway a line, but those first lines are too old for the web page to show.
 */
static void SendLog(AsyncWebServerRequest *request, bool download)
{
  uint32_t size;
  if (!FileSize(POWER_LOG, &size)) {
    request->send(503, "text/plain", "SD card missing or not working");
    return;
  }
  if (size == 0) {
    request->send(404, "text/plain", "Nothing logged yet");
    return;
  }
  uint32_t start = (!download && size > LOG_TAIL) ? size - LOG_TAIL : 0;
  // The size is sent first, so the browser knows when a part is missing
  AsyncWebServerResponse *response = request->beginResponse("text/plain", size - start,
    [request, start](uint8_t *buffer, size_t maxLen, size_t index) -> size_t {
      int count = ReadFile(POWER_LOG, start + index, buffer, maxLen);
      if (count > 0)
        return count;
      Serial.println("Can't read the log from the SD card, download stopped");
      request->client()->abort();       // not close(): that deletes the request while the library still uses it
      return 0;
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
  // All values in one request, used by the web page: {"datetime":"..","on":true,"seconds":0,"tubeseconds":0}
  // tubeseconds is null while the log has not been read
  server.on("/data", HTTP_GET, [](AsyncWebServerRequest *request) {
    uint32_t seconds, tubes;
    bool on = DeviceOnTime(&seconds);
    String json = String("{\"datetime\":\"") + CopyValue(Str_Datetime) +
                  "\",\"on\":" + (on ? "true" : "false") + ",\"seconds\":" + seconds +
                  ",\"tubeseconds\":" + (TubeRuntime(&tubes) ? String(tubes) : String("null")) + "}";
    request->send(200, "application/json", json);
  });
  server.on("/buizenbak.jpg", HTTP_GET, [](AsyncWebServerRequest *request) {
    request->send(SPIFFS, "/buizenbak.jpg", "image/jpeg");
  });
  // Route for root / web page
  server.on("/", HTTP_GET, [](AsyncWebServerRequest *request) {
    request->send(SPIFFS, Html, String(), false, processor);
  });
}
