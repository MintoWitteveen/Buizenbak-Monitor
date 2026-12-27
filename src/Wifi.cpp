#include "defines.h"
#if __has_include("secrets.h")
  #include "secrets.h"          // Wi-Fi names and passwords, not in git
#else
  #error "include/secrets.h is missing: copy include/secrets.example.h to include/secrets.h and fill in your Wi-Fi networks"
#endif

WiFiMulti wifiMulti;


void StartWifi(void) {

  WiFi.setHostname(HOSTNAME);   // must come before WiFi.mode()
  WiFi.mode(WIFI_STA);
  for (const WifiNetwork &n : WifiNetworks)
    wifiMulti.addAP(n.ssid, n.password);

  Serial.println("Connecting Wifi...");
  uint32_t start = millis();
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
    Serial.println("WiFi down, trying to reconnect...");
    if (wifiMulti.run() == WL_CONNECTED)
      Serial.printf("WiFi reconnected to %s, IP %s\r\n", WiFi.SSID().c_str(), WiFi.localIP().toString().c_str());
  }
  return (WiFi.status() == WL_CONNECTED);
}
