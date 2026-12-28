#include "defines.h"

WiFiMulti wifiMulti;
static int Networks = 0;        // number of networks read from WIFI_FILE

/*
 * Reads the Wi-Fi networks from WIFI_FILE on the SD card, one per line: name,password
 * The name ends at the first comma; the password can contain commas. Spaces around both are ignored, and so are empty
 * lines and lines that start with #. A line without a password is an open network.
 * Returns true when there is at least one network.
 */
static bool LoadNetworks(void)
{
  static char text[2048];
  uint32_t size;
  if (Networks > 0)
    return true;
  if (!FileSize(WIFI_FILE, &size) || size == 0)
    return false;
  int count = ReadFile(WIFI_FILE, 0, (uint8_t *)text, sizeof(text) - 1);
  if (count <= 0)
    return false;
  text[count] = 0;
  if (size > (uint32_t)count)
    Serial.printf("%s is too long, only the first %d bytes are used\r\n", WIFI_FILE, count);

  char *start = text;
  if (strncmp(start, "\xEF\xBB\xBF", 3) == 0)     // Notepad can put these bytes in front of the text
    start += 3;
  char *rest;
  for (char *line = strtok_r(start, "\r\n", &rest); line; line = strtok_r(nullptr, "\r\n", &rest)) {
    char *comma = strchr(line, ',');
    if (comma)
      *comma = 0;
    String name = line, password = comma ? comma + 1 : "";
    name.trim();
    password.trim();
    if (name.length() == 0 || name[0] == '#')
      continue;
    if (wifiMulti.addAP(name.c_str(), password.c_str()))
      Networks++;
    else
      Serial.printf("%s: network %s can't be used, check its line\r\n", WIFI_FILE, name.c_str());
  }
  memset(text, 0, sizeof(text));      // don't keep the passwords here
  if (Networks > 0)
    Serial.printf("%d Wi-Fi networks read from %s\r\n", Networks, WIFI_FILE);
  return Networks > 0;
}

void StartWifi(void) {

  WiFi.setHostname(HOSTNAME);   // must come before WiFi.mode()
  WiFi.mode(WIFI_STA);

  uint32_t start = millis();
  while (!LoadNetworks()) {     // PowerLogTask opens the SD card, that can still be going on
    if (millis() - start > WIFI_FILE_TIMEOUT) {
      Serial.printf("No Wi-Fi networks: put %s on the SD card. Starting without Wi-Fi\r\n", WIFI_FILE);
      return;                   // CheckWifi() keeps trying
    }
    delay(100);
  }

  Serial.println("Connecting Wifi...");
  start = millis();
  while (wifiMulti.run() != WL_CONNECTED) {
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

/*
 * Called every second. Only checks the status: wifiMulti.run() scans and connects, which blocks for
 * several seconds, so that is done at most once every WIFI_RETRY_INTERVAL while the connection is down.
 */
uint8_t CheckWifi(void)
{
  static uint32_t lastTry = 0;
  if (WiFi.status() == WL_CONNECTED)
    return 1;
  if (millis() - lastTry >= WIFI_RETRY_INTERVAL) {
    lastTry = millis();
    if (!LoadNetworks()) {
      Serial.printf("No Wi-Fi networks: %s is not on the SD card, or the card doesn't work\r\n", WIFI_FILE);
      return 0;
    }
    Serial.println("WiFi down, trying to reconnect...");
    if (wifiMulti.run() == WL_CONNECTED)
      Serial.printf("WiFi reconnected to %s, IP %s\r\n", WiFi.SSID().c_str(), WiFi.localIP().toString().c_str());
  }
  return (WiFi.status() == WL_CONNECTED);
}
