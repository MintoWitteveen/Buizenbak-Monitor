#include "defines.h"
#include <esp_timer.h>

/*
 * Logs when Oomsjaak's Buizenbak, which powers this board, is switched on and off.
 * This runs in its own task with a higher priority than loop(), so the Wi-Fi, which can block for many seconds,
 * never delays the power-off line. Only this task writes to the SD card or the
 * memory that is used instead (in this file 'the card' means either of them); the web server reads it.
 *
 * POWER_LOG, one line per event: date,time,ON   or   date,time,OFF,time it was on (hours:minutes:seconds)
 * Date and time come from NTP. The board has no clock of its own, so they are "unknown" when Oomsjaak's Buizenbak is
 * switched off before the first NTP time has arrived; the time it was on is still right.
 *
 * SESSION_FILE holds the OFF line to use when the board stops without logging one (a restart, or the power gone too
 * soon). It is renewed every minute, and added to POWER_LOG at the next start with ",estimated" behind it.
 *
 * Losing the power while writing can damage the card. So nothing uses the card (SdPaused) for SD_PAUSE_US after the OFF
 * line has been written, and after a start with the signal low: that can be a restart while the power fades away.
 */
#define SAMPLE_MS         10            // ms between readings of the pin
#define SAMPLES_NEEDED    5             // the pin must be the same this many times in a row: 50 ms
#define BOOT_SIGNAL_US    5000000LL     // pin high this soon after startup: Oomsjaak's Buizenbak was switched on at startup
#define SD_RETRY_US       60000000LL    // try a missing card again after this long
#define SESSION_SAVE_US   60000000LL    // time between updates of SESSION_FILE
#define SD_PAUSE_US       10000000LL    // leave the card alone this long; ends at once when switched on
#define OFF_RETRY_US      100000LL      // but this soon while the OFF line waits: the board is about to lose its power
#define OFF_RETRY_FOR_US  30000000LL    // until this long after switching off (then the board clearly keeps its power)

// The current session, for the web page
static portMUX_TYPE SessionLock = portMUX_INITIALIZER_UNLOCKED;
static bool    SessionOn = false;
static int64_t SessionStartUs = 0;
static bool     EndedKnown = false;     // the whole log has been added up
static uint32_t EndedSeconds = 0;       // all sessions that have ended

bool DeviceOnTime(uint32_t *seconds)
{
  portENTER_CRITICAL(&SessionLock);
  bool on = SessionOn;
  int64_t start = SessionStartUs;
  portEXIT_CRITICAL(&SessionLock);
  *seconds = on ? (esp_timer_get_time() - start) / 1000000 : 0;
  return on;
}

// Both are on whenever Oomsjaak's Buizenbak is on: only the hours before the log started differ
bool TotalRuntime(uint32_t *tubeSeconds, uint32_t *pickupSeconds)
{
  uint32_t session;
  Config config;
  bool configKnown = GetConfig(&config);
  DeviceOnTime(&session);
  portENTER_CRITICAL(&SessionLock);
  bool known = EndedKnown;
  uint32_t logged = EndedSeconds + session;
  portEXIT_CRITICAL(&SessionLock);
  *tubeSeconds = config.tubeStartHours * 3600 + logged;
  *pickupSeconds = config.pickupStartHours * 3600 + logged;
  return known && configKnown;
}

/*
 * Adds up the on-times of all OFF lines in POWER_LOG. Step() reads one small piece, so that a long log never keeps
 * PowerLogTask from watching the pin. After new lines it goes on where it was.
 */
struct LogTotal {
  bool     busy = true;       // there is something to read
  uint32_t seconds = 0;
  uint32_t position = 0;
  char     line[64];
  size_t   length = 0;

  void Restart(void) { busy = true; seconds = 0; position = 0; length = 0; }    // for another card

  // Returns true when the end of the log has been reached
  bool Step(void)
  {
    uint8_t piece[512];
    uint32_t size;
    if (!FileSize(POWER_LOG, &size))
      return false;
    int count = position < size ? ReadFile(POWER_LOG, position, piece, sizeof(piece)) : 0;
    if (count < 0)
      return false;
    position += count;
    for (int i = 0; i < count; i++) {
      if (piece[i] != '\n') {
        if (length < sizeof(line) - 1)
          line[length++] = piece[i];
        continue;
      }
      line[length] = 0;
      length = 0;
      unsigned h, m, s;
      const char *off = strstr(line, ",OFF,");
      if (off && sscanf(off, ",OFF,%u:%u:%u", &h, &m, &s) == 3)
        seconds += h * 3600 + m * 60 + s;
    }
    busy = count > 0;
    return !busy;
  }
};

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

static void FormatOff(char *out, size_t size, int64_t onUs, int64_t offUs, const char *remark)
{
  uint32_t seconds = (offUs - onUs + 500000) / 1000000;
  char when[24];
  FormatMoment(when, sizeof(when), offUs);
  snprintf(out, size, "%s,OFF,%02u:%02u:%02u%s\r\n", when,
           (unsigned)(seconds / 3600), (unsigned)(seconds / 60 % 60), (unsigned)(seconds % 60), remark);
}

static bool LogOff(int64_t onUs, int64_t offUs)
{
  char line[64];
  FormatOff(line, sizeof(line), onUs, offUs, "");
  if (!AppendFile(POWER_LOG, line))
    return false;
  Serial.printf("Logged: %s", line);
  return true;
}

static void SaveSession(int64_t onUs, int64_t nowUs)
{
  char line[64];
  FormatOff(line, sizeof(line), onUs, nowUs, ",estimated");
  OverwriteFile(SESSION_FILE, line);
}

// True when the last line of POWER_LOG is an ON line
static bool LastLineIsOn(void)
{
  uint32_t size;
  uint8_t end[5];
  return FileSize(POWER_LOG, &size) && size >= sizeof(end) &&
         ReadFile(POWER_LOG, size - sizeof(end), end, sizeof(end)) == (int)sizeof(end) &&
         memcmp(end, ",ON\r\n", sizeof(end)) == 0;
}

// Adds the estimated OFF line when the previous session has none. Returns false when the card failed
static bool CloseSession(void)
{
  uint32_t size;
  if (!FileSize(SESSION_FILE, &size))
    return false;
  if (size > 0) {
    char line[64];
    int count = ReadFile(SESSION_FILE, 0, (uint8_t *)line, sizeof(line) - 1);
    if (count < 0)
      return false;
    line[count] = 0;
    char *end = strchr(line, '\n');
    if (end && strstr(line, ",OFF,") && LastLineIsOn()) {
      end[1] = 0;
      if (!AppendFile(POWER_LOG, line))
        return false;
      Serial.printf("Previous session had no OFF line, logged: %s", line);
    }
  }
  return DeleteFile(SESSION_FILE);
}

// One line per restart of the board in RESTART_LOG, to see crashes and watchdog restarts. Only the last ones are kept
static bool LogRestart(void)
{
  char when[24], line[80];
  uint32_t size;
  if (!FileSize(RESTART_LOG, &size) || (size > MAX_RESTART_LOG && !RenameFile(RESTART_LOG, OLD_RESTART_LOG)))
    return false;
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
  int closeTries = 3;             // attempts left to close the previous session; limited, so it can't block the log
  int64_t onUs = 0, offUs = 0, changeUs = 0, savedUs = 0;
  int64_t sdTryUs = -SD_RETRY_US; // open the card at once
  int64_t pauseUs = 0;            // start of the pause for the card: now, or when the last OFF line was written
  int samples = 0;                // readings in a row that differ from deviceOn

  LogTotal total;
  uint32_t ended = 0;             // the total at the last time the whole log had been read
  uint32_t uncounted = 0;         // the session that just ended, until its OFF line is in the total
  bool totalKnown = false;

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
          closeTries = 3;         // in case the last OFF line could not be written
          savedUs = now - SESSION_SAVE_US;
          Serial.println("Oomsjaak's Buizenbak is on");
        } else {
          offUs = changeUs;
          uncounted = (offUs - onUs) / 1000000;
          offPending = true;
          Serial.println("Oomsjaak's Buizenbak is switched off");
        }
      }
    }

    portENTER_CRITICAL(&SessionLock);
    SessionOn = deviceOn;
    SessionStartUs = onUs;
    EndedKnown = totalKnown;
    EndedSeconds = ended + uncounted;
    portEXIT_CRITICAL(&SessionLock);

    SdPaused = !deviceOn && !offPending && now - pauseUs < SD_PAUSE_US;

    bool hurry = offPending && now - offUs < OFF_RETRY_FOR_US;
    if (!SdPaused && !SdReady && now - sdTryUs >= (hurry ? OFF_RETRY_US : SD_RETRY_US)) {
      sdTryUs = now;
      if (MintoSD()) {            // it can be another card
        total.Restart();
        ReloadConfig();
      }
    }

    if (SdReady && !SdPaused) {
      if (closeTries > 0) {
        closeTries = CloseSession() ? 0 : closeTries - 1;
        total.busy = true;
      }
      // The ON line waits for the NTP time, but not when Oomsjaak's Buizenbak is switched off before that.
      // It also waits for CloseSession(), which would otherwise take the new ON line for one without an OFF line
      if (onPending && closeTries == 0 && (TimeIsSet() || offPending))
        onPending = !LogOn(onUs);
      if (offPending && !onPending) {
        offPending = !LogOff(onUs, offUs);
        total.busy = true;
        if (!offPending) {
          pauseUs = esp_timer_get_time();
          SdPaused = true;
        }
      }
    }

    if (SdReady && !SdPaused) {
      if (deviceOn && !onPending && samples == 0 && now - savedUs >= SESSION_SAVE_US) {
        savedUs = now;
        SaveSession(onUs, now);
      }
      if (total.busy && !offPending && total.Step()) {
        ended = total.seconds;
        uncounted = 0;
        totalKnown = true;
      }
      if (!restartLogged && TimeIsSet() && !offPending)
        restartLogged = LogRestart();
      if (!offPending && samples == 0 && ConfigStep(totalKnown && !total.busy, ended)) {
        total.Restart();          // a new log was started: this session goes on in it, with a new ON line
        ended = 0;
        onPending = deviceOn;
      }
    }

    vTaskDelay(pdMS_TO_TICKS(SAMPLE_MS));
  }
}

void StartPowerLog(void)
{
  pinMode(POWER_SENSE_PIN, INPUT_PULLDOWN);   // reads low when Oomsjaak's Buizenbak doesn't drive the pin
  xTaskCreatePinnedToCore(PowerLogTask, "PowerLog", 8192, nullptr, 5, nullptr, ARDUINO_RUNNING_CORE);
}
