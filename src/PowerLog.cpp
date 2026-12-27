#include "defines.h"
#include <esp_timer.h>

/*
 * Logs when Oomsjaak's Buizenbak, which powers this board, is switched on and off.
 * This runs in its own task with a higher priority than loop(), so the Wi-Fi, which can block for many seconds,
 * never delays the power-off line. Only this task writes to the SD card; the web server reads it.
 *
 * POWER_LOG, one line per event: date,time,ON   or   date,time,OFF,time it was on (hours:minutes:seconds)
 * Date and time come from NTP. The board has no clock of its own, so they are "unknown" when Oomsjaak's Buizenbak is
 * switched off before the first NTP time has arrived; the time it was on is still right.
 */
#define SAMPLE_MS         10            // ms between readings of the pin
#define SAMPLES_NEEDED    5             // the pin must be the same this many times in a row: 50 ms
#define BOOT_SIGNAL_US    5000000LL     // pin high this soon after startup: Oomsjaak's Buizenbak was switched on at startup
#define SD_RETRY_US       60000000LL    // try a missing card again after this long
#define OFF_RETRY_US      100000LL      // but this soon while the OFF line waits: the board is about to lose its power
#define OFF_RETRY_FOR_US  30000000LL    // until this long after switching off (then the board clearly keeps its power)

// The current session, for the web page
static portMUX_TYPE SessionLock = portMUX_INITIALIZER_UNLOCKED;
static bool    SessionOn = false;
static int64_t SessionStartUs = 0;

bool DeviceOnTime(uint32_t *seconds)
{
  portENTER_CRITICAL(&SessionLock);
  bool on = SessionOn;
  int64_t start = SessionStartUs;
  portEXIT_CRITICAL(&SessionLock);
  *seconds = on ? (esp_timer_get_time() - start) / 1000000 : 0;
  return on;
}

// Why the board (re)started
const char *RestartReason(void)
{
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON:  return "power on or reset button";
    case ESP_RST_SW:       return "software restart";
    case ESP_RST_PANIC:    return "crash (panic)";
    case ESP_RST_INT_WDT:  return "interrupt watchdog";
    case ESP_RST_TASK_WDT: return "task watchdog (loop hung)";
    case ESP_RST_BROWNOUT: return "brownout (power supply dip)";
    default:               return "other";
  }
}

// "yyyy-mm-dd,hh:mm:ss" of the moment atUs (esp_timer time), or "unknown,unknown" while there is no NTP time
static void FormatMoment(char *out, size_t size, int64_t atUs)
{
  if (!TimeIsSet()) {
    snprintf(out, size, "unknown,unknown");
    return;
  }
  time_t moment = time(nullptr) - (time_t)((esp_timer_get_time() - atUs) / 1000000);
  struct tm t;
  localtime_r(&moment, &t);
  strftime(out, size, "%Y-%m-%d,%H:%M:%S", &t);
}

static bool LogOn(int64_t onUs)
{
  char when[24], line[40];
  FormatMoment(when, sizeof(when), onUs);
  snprintf(line, sizeof(line), "%s,ON\r\n", when);
  if (!AppendFile(POWER_LOG, line))
    return false;
  Serial.printf("Logged: %s", line);
  return true;
}

static bool LogOff(int64_t onUs, int64_t offUs)
{
  uint32_t seconds = (offUs - onUs + 500000) / 1000000;
  char when[24], line[64];
  FormatMoment(when, sizeof(when), offUs);
  snprintf(line, sizeof(line), "%s,OFF,%02u:%02u:%02u\r\n", when,
           (unsigned)(seconds / 3600), (unsigned)(seconds / 60 % 60), (unsigned)(seconds % 60));
  if (!AppendFile(POWER_LOG, line))
    return false;
  Serial.printf("Logged: %s", line);
  return true;
}

// One line per restart of the board in RESTART_LOG, to see crashes and watchdog restarts
static bool LogRestart(void)
{
  char when[24], line[80];
  FormatMoment(when, sizeof(when), 0);
  snprintf(line, sizeof(line), "%s,%s\r\n", when, RestartReason());
  return AppendFile(RESTART_LOG, line);
}

static void PowerLogTask(void *)
{
  bool deviceOn = false;          // only true after the pin has been high
  bool onPending = false;         // the ON line still has to be written
  bool offPending = false;        // the OFF line still has to be written
  bool restartLogged = false;
  bool firstOn = true;
  int64_t onUs = 0, offUs = 0, changeUs = 0, sdTryUs = 0;
  int samples = 0;                // readings in a row that differ from deviceOn

  MintoSD();

  for (;;) {
    int64_t now = esp_timer_get_time();
    bool high = digitalRead(POWER_SENSE_PIN);

    if (high == deviceOn) {
      samples = 0;
    } else {
      if (samples++ == 0)
        changeUs = now;
      if (samples >= SAMPLES_NEEDED) {
        samples = 0;
        deviceOn = high;
        if (deviceOn) {
          onUs = (firstOn && changeUs < BOOT_SIGNAL_US) ? 0 : changeUs;
          firstOn = false;
          onPending = true;
          offPending = false;
          Serial.println("Oomsjaak's Buizenbak is on");
        } else {
          offUs = changeUs;
          offPending = true;
          Serial.println("Oomsjaak's Buizenbak is switched off");
        }
      }
    }

    portENTER_CRITICAL(&SessionLock);
    SessionOn = deviceOn;
    SessionStartUs = onUs;
    portEXIT_CRITICAL(&SessionLock);

    bool hurry = offPending && now - offUs < OFF_RETRY_FOR_US;
    if (!SdReady && now - sdTryUs >= (hurry ? OFF_RETRY_US : SD_RETRY_US)) {
      sdTryUs = now;
      MintoSD();
    }

    if (SdReady) {
      // The ON line waits for the NTP time, but not when Oomsjaak's Buizenbak is switched off before that
      if (onPending && (TimeIsSet() || offPending))
        onPending = !LogOn(onUs);
      if (offPending && !onPending)
        offPending = !LogOff(onUs, offUs);
      if (!restartLogged && TimeIsSet() && !offPending)
        restartLogged = LogRestart();
    }

    vTaskDelay(pdMS_TO_TICKS(SAMPLE_MS));
  }
}

void StartPowerLog(void)
{
  pinMode(POWER_SENSE_PIN, INPUT_PULLDOWN);   // reads low when Oomsjaak's Buizenbak doesn't drive the pin
  xTaskCreatePinnedToCore(PowerLogTask, "PowerLog", 8192, nullptr, 5, nullptr, 1);
}
