#include "defines.h"
#include <esp_sntp.h>
#include <WiFiUdp.h>
#include <sys/time.h>

/*
 * Time comes from the ESP32's own SNTP client. It syncs in the background (every 3 hours, and keeps
 * retrying by itself when there is no network), so loop() never has to wait for it.
 * The time zone rule below does summer and winter time, so localtime() always gives the right local time.
 */
#define NTP_SERVER "pool.ntp.org"
#define TZ_INFO    "CET-1CEST,M3.5.0,M10.5.0/3"   // Europe/Amsterdam: CET, CEST from last Sunday of March 02:00 to last Sunday of October 03:00

// The clock starts at 1970; anything after 2023 means we have NTP time
bool TimeIsSet(void)
{
    return time(nullptr) > 1700000000;
}

// Call before anything uses local time: after a crash or watchdog restart the clock still has the time, but not the zone
void SetTimeZone(void)
{
    setenv("TZ", TZ_INFO, 1);
    tzset();
}

/*
 * Asks the NTP server for the time once and sets the clock. Waits at most 1 s for the answer.
 * Only used at startup: SNTP waits a random 0 to 5 s before its first request, and 15 s or more after a lost one.
 */
static bool AskTime(void)
{
    WiFiUDP udp;
    uint8_t p[48] = {0};
    p[0] = 0x23;                                        // NTP version 4, client
    uint32_t id = esp_random();
    memcpy(p + 40, &id, 4);                             // the server sends this back, so we recognise our answer

    if (!udp.begin(49152 + esp_random() % 16384) || !udp.beginPacket(NTP_SERVER, 123))
        return false;
    udp.write(p, sizeof(p));
    if (!udp.endPacket())
        return false;

    uint32_t sent = millis();
    while (millis() - sent < 1000) {
        if (udp.parsePacket() >= (int)sizeof(p) && udp.read(p, sizeof(p)) == (int)sizeof(p)) {
            uint32_t roundTrip = millis() - sent;
            bool valid = (p[0] & 0x07) == 4 && (p[0] >> 6) != 3 &&      // from a server that has the time itself
                         p[1] >= 1 && p[1] <= 15 && memcmp(p + 24, &id, 4) == 0;
            if (valid) {
                uint32_t seconds  = (uint32_t)p[40] << 24 | (uint32_t)p[41] << 16 | (uint32_t)p[42] << 8 | p[43];
                uint32_t ms = (p[44] * 1000UL) / 256 + roundTrip / 2;   // fraction of a second, plus the way back
                struct timeval tv;
                tv.tv_sec  = (uint32_t)(seconds - 2208988800UL) + ms / 1000;    // NTP counts from 1900, the clock from 1970
                tv.tv_usec = (ms % 1000) * 1000;
                settimeofday(&tv, nullptr);
                return true;
            }
        }
        delay(5);
    }
    return false;
}

// Waits about NTP_SETUP_TIMEOUT ms at most for the first time. The board also works without time.
uint8_t SetupNTP(void)
{
    configTzTime(TZ_INFO, NTP_SERVER);
    uint32_t start = millis();
    if (WiFi.status() == WL_CONNECTED) {
        while (!TimeIsSet() && millis() - start < NTP_SETUP_TIMEOUT) {
            if (!AskTime())
                delay(250);
        }
    }
    if (TimeIsSet())
        Serial.printf("Time from NTP received after %lu ms\r\n", (unsigned long)(millis() - start));
    else
        Serial.println("No time from NTP yet, keeps trying in the background");
    return TimeIsSet();
}

// Called once a minute from loop(): while there is still no time, ask again (doesn't wait for the answer)
void CheckNTP(void)
{
    if (!TimeIsSet() && WiFi.status() == WL_CONNECTED) {
        Serial.println("No NTP time yet, asking again");
        sntp_restart();
    }
}
