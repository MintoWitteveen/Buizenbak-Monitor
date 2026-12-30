#include "defines.h"

static WiFiMulti *wifiMulti = new WiFiMulti;
static int Networks = 0;                      // number of networks read from WIFI_FILE
static volatile bool NetworksChanged = false; // on the config page: read them again
static volatile bool NetworkAdded = false;    // and try to connect
static ScanState Scan = SCAN_NONE;            // this and Found are guarded by LOCK_VALUES()
static std::vector<FoundNetwork> Found;

/*
 * WIFI_FILE has one network per line: name,password
 * The name ends at the first comma; the password can contain commas. Spaces around both are ignored, and so are empty
 * lines and lines that start with #. A line without a password is an open network.
 * Returns false when the line is not a network.
 */
static bool ParseLine(const String &line, String *name, String *password)
{
  int comma = line.indexOf(',');
  *name = comma < 0 ? line : line.substring(0, comma);
  *password = comma < 0 ? String() : line.substring(comma + 1);
  name->trim();
  password->trim();
  return name->length() > 0 && (*name)[0] != '#';
}

// Reads the lines of WIFI_FILE. Returns false when that failed; without the file there are just no lines
static bool ReadLines(std::vector<String> *lines)
{
  uint32_t size;
  lines->clear();
  if (!FileSize(WIFI_FILE, &size))
    return false;
  if (size == 0)
    return true;
  std::vector<char> text(MAX_WIFI_FILE);
  int count = ReadFile(WIFI_FILE, 0, (uint8_t *)text.data(), text.size() - 1);
  if (count < 0)
    return false;
  text[count] = 0;
  if (size > (uint32_t)count)
    Serial.printf("%s is too long, only the first %d bytes are used\r\n", WIFI_FILE, count);

  char *start = text.data();
  if (strncmp(start, "\xEF\xBB\xBF", 3) == 0)     // Notepad can put these bytes in front of the text
    start += 3;
  char *rest;
  for (char *line = strtok_r(start, "\r\n", &rest); line; line = strtok_r(nullptr, "\r\n", &rest)) {
    lines->push_back(line);
    lines->back().trim();
  }
  return true;
}

bool NetworkNames(std::vector<String> *names)
{
  std::vector<String> lines;
  String name, password;
  names->clear();
  if (!ReadLines(&lines))
    return false;
  for (const String &line : lines)
    if (ParseLine(line, &name, &password))
      names->push_back(name);
  return true;
}

// WIFI_FILE can't hold other names
static bool ValidName(const String &name)
{
  String trimmed = name;
  trimmed.trim();
  for (char c : name)
    if ((uint8_t)c < ' ')
      return false;
  return name.length() >= 1 && name.length() <= 31 && name[0] != '#' && name.indexOf(',') < 0 && trimmed == name;
}

const char *ChangeNetwork(const String &name, const String &password, bool remove)
{
  if (!remove) {
    String trimmedPassword = password;
    trimmedPassword.trim();
    if (!ValidName(name))
      return "The name of a network has 1 to 31 characters, without a comma, a space at the start or end, or # at the start";
    if ((password.length() > 0 && password.length() < 8) || password.length() > 64 || trimmedPassword != password)
      return "The password of a network has 8 to 64 characters, without a space at the start or end; leave it empty for an open network";
    for (char c : password)
      if ((uint8_t)c < ' ')
        return "The password has a character that can't be used";
  }
  std::vector<String> lines;
  if (!ReadLines(&lines))
    return STORAGE_ERROR;
  String text, oldName, oldPassword;
  for (const String &line : lines)            // keep everything else, also the lines with #
    if (line.length() > 0 && !(ParseLine(line, &oldName, &oldPassword) && oldName == name))
      text += line + "\r\n";
  if (!remove)
    text += password.length() > 0 ? name + "," + password + "\r\n" : name + "\r\n";
  if (text.length() >= MAX_WIFI_FILE)
    return "There is no room for another network: remove one first";
  if (!SaveNetworks(text.c_str()))
    return "Not saved: " STORAGE_ERROR;
  NetworkAdded = !remove;
  NetworksChanged = true;
  return nullptr;
}

// Reads the networks for wifiMulti, once. Returns true when there is at least one
static bool LoadNetworks(void)
{
  std::vector<String> lines;
  String name, password;
  if (Networks > 0)
    return true;
  if (!ReadLines(&lines))
    return false;
  for (const String &line : lines) {
    if (!ParseLine(line, &name, &password))
      continue;
    if (wifiMulti->addAP(name.c_str(), password.c_str()))
      Networks++;
    else
      Serial.printf("%s: network %s can't be used, check its line\r\n", WIFI_FILE, name.c_str());
  }
  if (Networks > 0)
    Serial.printf("%d Wi-Fi networks read from %s\r\n", Networks, WIFI_FILE);
  return Networks > 0;
}

// Starts the network of the board itself, next to trying the known ones. Its password is on the config page
static bool StartSetup(void)
{
  Config config;
  if (!GetConfig(&config) || !WiFi.softAP(SETUP_NAME, config.setupPassword))
    return false;
  Serial.printf("No Wi-Fi: connect to network %s, password %s, and open http://%s/config\r\n",
                SETUP_NAME, config.setupPassword, WiFi.softAPIP().toString().c_str());
  return true;
}

void StartWifi(void) {

  WiFi.setHostname(HOSTNAME);   // must come before WiFi.mode()
  WiFi.mode(WIFI_STA);

  uint32_t start = millis(), size;
  while (!LoadNetworks()) {     // PowerLogTask opens the SD card or memory, that can still be going on
    if (millis() - start > WIFI_FILE_TIMEOUT || (FileSize(WIFI_FILE, &size) && size == 0)) {
      Serial.println("No Wi-Fi networks known yet, starting without Wi-Fi");
      return;                   // CheckWifi() keeps trying
    }
    delay(100);
  }

  Serial.println("Connecting Wifi...");
  start = millis();
  while (wifiMulti->run() != WL_CONNECTED) {
    if (millis() - start > WIFI_CONNECT_TIMEOUT) {      // don't hang here: start without Wi-Fi, CheckWifi() keeps trying
      Serial.printf("No WiFi after %d s, starting without it; retrying every %d s\r\n",
                    WIFI_CONNECT_TIMEOUT/1000, WIFI_RETRY_INTERVAL/1000);
      break;
    }
    Serial.println("Waiting for WiFi...");
    delay(1000);
  };

  if (WiFi.status() == WL_CONNECTED) {
      Serial.println("");
      Serial.print("WiFi connected to ");
      Serial.println(WiFi.SSID());
      Serial.println("IP address: ");
      Serial.println(WiFi.localIP());
  }
}

void AskScan(void)
{
  LOCK_VALUES();
  Scan = SCAN_BUSY;
  UNLOCK_VALUES();
}

ScanState ScanResult(std::vector<FoundNetwork> *found)
{
  LOCK_VALUES();
  ScanState state = Scan;
  if (found && state == SCAN_DONE)
    *found = Found;
  UNLOCK_VALUES();
  return state;
}

// Takes about 2 seconds. In that time the web page answers slowly, also through the network of the board itself
static void ScanNetworks(void)
{
  int count = WiFi.scanNetworks(false, false, false, 120);
  if (count < 0 && WiFi.status() != WL_CONNECTED) {     // not possible while it tries to connect: stop that first
    WiFi.disconnect();
    delay(100);
    count = WiFi.scanNetworks(false, false, false, 120);
  }
  std::vector<FoundNetwork> found;
  for (int i = 0; i < count && found.size() < MAX_FOUND_NETWORKS; i++) {      // the strongest comes first
    FoundNetwork network = { WiFi.SSID(i), WiFi.RSSI(i), WiFi.encryptionType(i) == WIFI_AUTH_OPEN };
    bool known = false;                                 // several access points can have the same name
    for (const FoundNetwork &other : found)
      known = known || other.name == network.name;
    if (!known && ValidName(network.name))
      found.push_back(network);
  }
  WiFi.scanDelete();
  Serial.printf("Searched for Wi-Fi networks: %d\r\n", count);
  LOCK_VALUES();
  Found.swap(found);
  Scan = count < 0 ? SCAN_FAILED : SCAN_DONE;
  UNLOCK_VALUES();
}

/*
 * Called every second. Only checks the status: wifiMulti->run() scans and connects, which blocks for
 * several seconds, so that is done at most once every WIFI_RETRY_INTERVAL while the connection is down, and less often
 * while somebody uses the network of the board itself, because it interrupts that.
 * After adding a network through the network of the board itself, that one is stopped first, so that the board connects
 * in the same way as after a restart. It comes back when none of the networks can be reached.
 */
uint8_t CheckWifi(void)
{
  static uint32_t lastTry = 0, changedAt = 0, addedAt = 0;
  static bool wasUp = false, setupOn = false;
  static bool trying = false;   // a network was added through the network of the board itself
  if (ScanResult(nullptr) == SCAN_BUSY)
    ScanNetworks();
  if (NetworksChanged) {
    NetworksChanged = false;
    delete wifiMulti;           // it has no function to remove a network
    wifiMulti = new WiFiMulti;
    Networks = 0;
    LoadNetworks();
    lastTry = millis() - 5 * WIFI_RETRY_INTERVAL;     // try them at once
    if (NetworkAdded && setupOn) {
      trying = true;
      addedAt = millis();
    }
    NetworkAdded = false;
  }

  bool up = WiFi.status() == WL_CONNECTED;
  if (up != wasUp) {
    wasUp = up;
    changedAt = millis();
  }
  if (up) {
    trying = false;
    if (setupOn && millis() - changedAt >= SETUP_STAY) {
      setupOn = false;
      WiFi.softAPdisconnect(true);
      Serial.println("The Wi-Fi works, network " SETUP_NAME " stopped");
    }
    return 1;
  }
  if (trying) {
    if (millis() - addedAt < SETUP_ANSWER)
      return 0;
    if (setupOn) {
      setupOn = false;
      WiFi.softAPdisconnect(true);
      Serial.println("Network " SETUP_NAME " stopped, to try the added network");
    }
    if (millis() - addedAt >= SETUP_TRY) {
      trying = false;
      setupOn = StartSetup();
    }
  }
  if (!trying && !setupOn && (Networks == 0 || millis() - changedAt >= SETUP_AFTER))
    setupOn = StartSetup();

  uint32_t interval = trying ? 2000 : setupOn && WiFi.softAPgetStationNum() > 0 ? 3 * WIFI_RETRY_INTERVAL : WIFI_RETRY_INTERVAL;
  if (millis() - lastTry >= interval) {
    lastTry = millis();
    if (!LoadNetworks()) {
      Serial.println("No Wi-Fi networks known: add one on the config page");
      return 0;
    }
    Serial.println("WiFi down, trying to reconnect...");
    if (wifiMulti->run() == WL_CONNECTED)
      Serial.printf("WiFi reconnected to %s, IP %s\r\n", WiFi.SSID().c_str(), WiFi.localIP().toString().c_str());
  }
  return (WiFi.status() == WL_CONNECTED);
}
