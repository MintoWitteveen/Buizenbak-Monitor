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
  if (var == "STORAGEERROR")
    return STORAGE_ERROR;
  if (var == "PASSWORDSTATE") {
    Config config;
    return !GetConfig(&config) ? "unknown" : config.password[0] ? "set" : "none";
  }
  return String();
}

#define PAUSED_TEXT "Just switched off: the " STORAGE_NAME " can be used again in a few seconds"
#define ENTRY_SIZE 72     // bytes in the log for one row of the table (an ON and an OFF line), at most

/*
 * Sends POWER_LOG or OLD_LOG, piece by piece so a large file fits. The whole file as a download, otherwise only
 * the end. That can start halfway a line, but those first lines are too old for the web page to show.
 */
static void SendLog(AsyncWebServerRequest *request, const char *file, bool download)
{
  uint32_t size;
  if (SdPaused) {                       // 423: the page keeps its table and tries again
    request->send(423, "text/plain", PAUSED_TEXT);
    return;
  }
  if (!FileSize(file, &size)) {
    request->send(503, "text/plain", STORAGE_ERROR);
    return;
  }
  if (size == 0) {
    request->send(404, "text/plain", "Nothing logged yet");
    return;
  }
  Config config;
  GetConfig(&config);
  uint32_t tail = (config.logLines + 8) * ENTRY_SIZE;     // some more than the table needs
  uint32_t start = (!download && size > tail) ? size - tail : 0;
  // The size is sent first, so the browser knows when a part is missing
  AsyncWebServerResponse *response = request->beginResponse("text/plain", size - start,
    [request, file, start](uint8_t *buffer, size_t maxLen, size_t index) -> size_t {
      int count = ReadFile(file, start + index, buffer, maxLen);
      if (count > 0)
        return count;
      Serial.println("Can't read the log, download stopped");
      request->client()->abort();       // not close(): that deletes the request while the library still uses it
      return 0;
    });
  if (download)
    response->addHeader("Content-Disposition", String("attachment; filename=\"") + file + "\"");
  response->addHeader("Cache-Control", "no-store");
  request->send(response);
}

// Text between quotes for JSON
static String JsonText(const char *text)
{
  String json = "\"";
  for (; *text; text++) {
    if (*text == '"' || *text == '\\')
      json += '\\';
    json += (uint8_t)*text < ' ' ? ' ' : *text;
  }
  return json + "\"";
}

// Text for the web page when the logs have almost filled the memory, as JSON. A new log only makes room by removing OLD_LOG
static String MemoryWarning(void)
{
  uint32_t room = StorageRoom(), oldSize;
  if (room >= STORAGE_LOW)
    return "null";
  bool oldLog = FileSize(OLD_LOG, &oldSize) && oldSize >= STORAGE_LOW / 2;
  return JsonText((String(room > 0 ? "The memory for the log is almost full. "
                                   : "The memory for the log is full: nothing is logged any more. ") +
                   (oldLog ? "Download the previous log on the config page, then start a new log there: that removes the previous one."
                           : "Download the log, then start a new log on the config page.")).c_str());
}

// The answer to the config page. Only the names of the networks, never their passwords
static String Settings(const Config &config)
{
  uint32_t oldSize;
  bool oldLog = FileSize(OLD_LOG, &oldSize) && oldSize > 0;
  std::vector<String> names;
  String networks = "null";             // can't be read now
  if (NetworkNames(&names)) {
    networks = "[";
    for (const String &name : names)
      networks += (networks.length() > 1 ? "," : "") + JsonText(name.c_str());
    networks += "]";
  }
  return String("{\"hours\":") + config.tubeStartHours + ",\"pickupname\":" + JsonText(config.pickupName) +
         ",\"pickuphours\":" + config.pickupStartHours + ",\"loglines\":" + config.logLines +
         ",\"networks\":" + networks + ",\"setupname\":" + JsonText(SETUP_NAME) +
         ",\"setuppassword\":" + JsonText(config.setupPassword) +
         ",\"oldlog\":" + (oldLog ? "true" : "false") + "}";
}

// Reads a whole number from min to max. Returns false when the text is something else
static bool ParseNumber(const String &text, uint32_t min, uint32_t max, uint32_t *number)
{
  if (text.length() < 1 || text.length() > 6)
    return false;
  for (char c : text)
    if (!isDigit(c))
      return false;
  uint32_t n = text.toInt();
  if (n < min || n > max)
    return false;
  *number = n;
  return true;
}

static void SendScan(AsyncWebServerRequest *request, bool start)
{
  std::vector<FoundNetwork> found;
  ScanState state = ScanResult(&found);
  if ((start && state != SCAN_BUSY) || state == SCAN_NONE) {
    AskScan();
    state = SCAN_BUSY;
  }
  if (state == SCAN_BUSY) {
    request->send(202, "text/plain", "Searching");
    return;
  }
  if (state == SCAN_FAILED) {
    request->send(503, "text/plain", "The search didn't work, try again");
    return;
  }
  String json = "[";
  for (const FoundNetwork &network : found)
    json += String(json.length() > 1 ? "," : "") + "{\"name\":" + JsonText(network.name.c_str()) +
            ",\"signal\":" + network.signal + ",\"open\":" + (network.open ? "true" : "false") + "}";
  request->send(200, "application/json", json + "]");
}

/*
 * The config page sends the password with every request, so there is nothing to log out of. Answers with the settings.
 * password           check the password
 * password, choose   the first time: this becomes the password
 * password, hours, pickupname, pickuphours, loglines    save the settings (one or more)
 * password, addnetwork, networkpassword    add a Wi-Fi network, or change its password
 * password, removenetwork                  remove a Wi-Fi network
 * password, scan     search for Wi-Fi networks. With scan=start it answers 202; ask again with scan=result until it is 200:
 *                    [{"name":"..","signal":-60,"open":false}], the strongest first
 * password, newlog, newtubes, newpickup    start a new log; the last two (optional) set the hours of that part to 0
 */
static void HandleConfig(AsyncWebServerRequest *request)
{
  static uint32_t wrongAt = 0;
  static bool wrong = false;          // the last password was wrong
  auto value = [request](const char *name) {
    return request->hasParam(name, true) ? request->getParam(name, true)->value() : String();
  };
  Config config;
  bool changed = false;
  if (!SdReady || !GetConfig(&config)) {
    request->send(503, "text/plain", STORAGE_ERROR);
    return;
  }
  String password = value("password");

  if (config.password[0] == 0) {
    if (!request->hasParam("choose", true)) {
      request->send(409, "text/plain", "No password chosen yet: open this page again");
      return;
    }
    String trimmed = password;
    trimmed.trim();
    bool valid = password.length() >= 4 && password.length() < sizeof(config.password) && trimmed == password;
    for (char c : password)
      valid = valid && (uint8_t)c >= ' ';     // no line ends: it is one line in the file
    if (!valid) {
      request->send(400, "text/plain", "Use 4 to 32 characters, without a space at the start or the end");
      return;
    }
    strlcpy(config.password, password.c_str(), sizeof(config.password));
    changed = true;
  } else {
    if (wrong && millis() - wrongAt < 2000) {   // makes trying many passwords slow
      request->send(429, "text/plain", "Wait 2 seconds and try again");
      return;
    }
    wrong = password != config.password;
    if (wrong) {
      wrongAt = millis();
      request->send(401, "text/plain", "Wrong password");
      return;
    }
  }

  if (!changed && request->hasParam("scan", true)) {
    SendScan(request, value("scan") == "start");
    return;
  }

  if (request->hasParam("hours", true)) {
    if (!ParseNumber(value("hours"), 0, MAX_START_HOURS, &config.tubeStartHours)) {
      request->send(400, "text/plain", "The hours of the tubes must be a whole number from 0 to " + String(MAX_START_HOURS));
      return;
    }
    changed = true;
  }
  if (request->hasParam("pickupname", true)) {
    String name = value("pickupname");
    name.trim();
    bool valid = name.length() > 0 && name.length() < sizeof(config.pickupName);
    for (char c : name)
      valid = valid && (uint8_t)c >= ' ';     // no line ends: it is one line in the file
    if (!valid) {
      request->send(400, "text/plain", "The name of the pickup element is empty or too long");
      return;
    }
    strlcpy(config.pickupName, name.c_str(), sizeof(config.pickupName));
    changed = true;
  }
  if (request->hasParam("pickuphours", true)) {
    if (!ParseNumber(value("pickuphours"), 0, MAX_START_HOURS, &config.pickupStartHours)) {
      request->send(400, "text/plain", "The hours of the pickup element must be a whole number from 0 to " + String(MAX_START_HOURS));
      return;
    }
    changed = true;
  }
  if (request->hasParam("loglines", true)) {
    if (!ParseNumber(value("loglines"), 1, MAX_LOG_LINES, &config.logLines)) {
      request->send(400, "text/plain", "The number of log lines must be a whole number from 1 to " + String(MAX_LOG_LINES));
      return;
    }
    changed = true;
  }
  if (changed && SdPaused) {
    request->send(423, "text/plain", PAUSED_TEXT);
    return;
  }
  if (changed && !SaveConfig(config)) {
    request->send(503, "text/plain", "Not saved: " STORAGE_ERROR);
    return;
  }
  if (request->hasParam("newlog", true)) {
    if (SdPaused || !StartNewLog(request->hasParam("newtubes", true), request->hasParam("newpickup", true))) {
      request->send(503, "text/plain", SdPaused ? PAUSED_TEXT : "Not done: the log is still being read, or the " STORAGE_NAME " doesn't work");
      return;
    }
    GetConfig(&config);
  }
  bool remove = request->hasParam("removenetwork", true);
  if (remove || request->hasParam("addnetwork", true)) {
    const char *error = SdPaused ? PAUSED_TEXT : remove ? ChangeNetwork(value("removenetwork"), "", true)
                                               : ChangeNetwork(value("addnetwork"), value("networkpassword"), false);
    if (error) {
      request->send(SdPaused ? 423 : 400, "text/plain", error);
      return;
    }
  }
  request->send(200, "application/json", Settings(config));
}

void SetupServerONs(void)
{
  server.on("/log", HTTP_GET, [](AsyncWebServerRequest *request) { SendLog(request, POWER_LOG, false); });
  server.on("/download", HTTP_GET, [](AsyncWebServerRequest *request) { SendLog(request, POWER_LOG, true); });
  server.on("/oldlog", HTTP_GET, [](AsyncWebServerRequest *request) { SendLog(request, OLD_LOG, true); });
  // All values in one request, used by the web page:
  // {"datetime":"..","on":true,"seconds":0,"tubeseconds":0,"pickupname":"..","pickupseconds":0,"loglines":20,"logsize":0,"oldlogsize":0,
  // "logroom":0,"logspace":0,"warning":null}
  // tubeseconds and pickupseconds are null while the log has not been read; warning is a text when the memory is almost full
  // logsize, oldlogsize: bytes in the log and in the previous one, null while they can't be read; logroom: bytes left of logspace, for the log and the previous one together
  server.on("/data", HTTP_GET, [](AsyncWebServerRequest *request) {
    uint32_t seconds, tubes, pickup, size;
    Config config;
    GetConfig(&config);
    bool on = DeviceOnTime(&seconds);
    bool known = TotalRuntime(&tubes, &pickup);
    String json = String("{\"datetime\":\"") + CopyValue(Str_Datetime) +
                  "\",\"on\":" + (on ? "true" : "false") + ",\"seconds\":" + seconds +
                  ",\"tubeseconds\":" + (known ? String(tubes) : String("null")) +
                  ",\"pickupname\":" + JsonText(config.pickupName) +
                  ",\"pickupseconds\":" + (known ? String(pickup) : String("null")) +
                  ",\"loglines\":" + config.logLines + ",\"logsize\":" + (FileSize(POWER_LOG, &size) ? String(size) : String("null")) +
                  ",\"oldlogsize\":" + (FileSize(OLD_LOG, &size) ? String(size) : String("null")) +
                  ",\"logroom\":" + StorageRoom() + ",\"logspace\":" + StorageSpace() +
                  ",\"warning\":" + MemoryWarning() + "}";
    request->send(200, "application/json", json);
  });
  server.on("/buizenbak.jpg", HTTP_GET, [](AsyncWebServerRequest *request) {
    request->send(SPIFFS, "/buizenbak.jpg", "image/jpeg");
  });
  server.on("/config", HTTP_GET, [](AsyncWebServerRequest *request) {
    AsyncWebServerResponse *response = request->beginResponse(SPIFFS, ConfigHtml, String(), false, processor);
    if (response)
      response->addHeader("Cache-Control", "no-store");
    request->send(response);
  });
  server.on("/config", HTTP_POST, HandleConfig);
  server.on("/usage", HTTP_GET, [](AsyncWebServerRequest *request) {
    request->send(SPIFFS, UsageHtml, String(), false, processor);
  });
  // Route for root / web page
  server.on("/", HTTP_GET, [](AsyncWebServerRequest *request) {
    request->send(SPIFFS, Html, String(), false, processor);
  });
}
