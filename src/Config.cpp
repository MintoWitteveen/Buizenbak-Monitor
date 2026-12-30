#include "defines.h"

/*
 * The settings that can be changed on the config page. They are in CONFIG_FILE, next to the log, one per line: name=value
 * PowerLogTask does all reading and writing, in ConfigStep(). The web server only uses the copy in memory and asks for
 * a save, because only PowerLogTask writes to the card. WIFI_FILE is saved in the same way.
 * To add a setting: add it to struct Config, ReadConfig(), WriteConfig(), the /config route and data/config.html.
 */
enum SaveState { IDLE, ASKED, WRITING, SAVED, FAILED };

static portMUX_TYPE ConfigLock = portMUX_INITIALIZER_UNLOCKED;    // guards everything below
static Config    Current;
static Config    Wanted;                // to be saved
static char      WantedNetworks[MAX_WIFI_FILE];
enum SaveKind { SETTINGS, NETWORKS, NEW_LOG };
static SaveKind  Kind = SETTINGS;       // what was asked: save Wanted, save WantedNetworks, or start a new log
static bool      NewTubes, NewPickup;   // for NEW_LOG
static bool      Loaded = false;        // Current has been read from the card
static SaveState Save = IDLE;

// Returns false when the card failed. Without a file, or without a line for it, a setting keeps its default
static bool ReadConfig(Config *config)
{
  char text[512];
  uint32_t size;
  if (!FileSize(CONFIG_FILE, &size))
    return false;
  int count = size > 0 ? ReadFile(CONFIG_FILE, 0, (uint8_t *)text, sizeof(text) - 1) : 0;
  if (count < 0)
    return false;
  text[count] = 0;

  char *rest;
  for (char *line = strtok_r(text, "\r\n", &rest); line; line = strtok_r(nullptr, "\r\n", &rest)) {
    char *equals = strchr(line, '=');
    if (!equals)
      continue;
    *equals = 0;
    String name = line, value = equals + 1;
    name.trim();
    value.trim();
    if (name == "tube_start_hours")
      config->tubeStartHours = constrain(value.toInt(), 0, MAX_START_HOURS);
    else if (name == "pickup_start_hours")
      config->pickupStartHours = constrain(value.toInt(), 0, MAX_START_HOURS);
    else if (name == "pickup_name" && value.length() > 0)
      strlcpy(config->pickupName, value.c_str(), sizeof(config->pickupName));
    else if (name == "log_lines")
      config->logLines = constrain(value.toInt(), 1, MAX_LOG_LINES);
    else if (name == "password")
      strlcpy(config->password, value.c_str(), sizeof(config->password));
    else if (name == "new_log")
      config->newLog = value == "1";
    else if (name == "setup_password")
      strlcpy(config->setupPassword, value.c_str(), sizeof(config->setupPassword));
  }
  return true;
}

// Replaces the whole file
static bool WriteWhole(const char *fileName, String text)
{
  uint32_t oldSize;
  if (!FileSize(fileName, &oldSize))
    return false;
  while (text.length() < oldSize && text.length() < MAX_WIFI_FILE)    // OverwriteFile() may not shorten the file: blank out the old end
    text += ' ';
  return OverwriteFile(fileName, text.c_str());
}

static bool WriteConfig(const Config &config)
{
  String text = String("tube_start_hours=") + config.tubeStartHours +
                "\r\npickup_start_hours=" + config.pickupStartHours + "\r\npickup_name=" + config.pickupName +
                "\r\nlog_lines=" + config.logLines +
                "\r\npassword=" + config.password + "\r\nsetup_password=" + config.setupPassword + "\r\n";
  if (config.newLog)
    text += "new_log=1\r\n";
  return WriteWhole(CONFIG_FILE, text);
}

// 10 characters that can't be mistaken for each other
static void MakeSetupPassword(Config *config)
{
  static const char letters[] = "abcdefghjkmnpqrstuvwxyz23456789";
  for (int i = 0; i < 10; i++)
    config->setupPassword[i] = letters[esp_random() % (sizeof(letters) - 1)];
  config->setupPassword[10] = 0;
}

/*
 * Renaming the log and changing the start hours must go together, or hours are lost or counted twice after a power cut.
 * So the new hours are saved first, with new_log=1. When that is still there at the next start, the rest is done then.
 */
static bool FinishNewLog(Config *config)
{
  uint32_t size;
  if (!FileSize(POWER_LOG, &size) || (size > 0 && !RenameFile(POWER_LOG, OLD_LOG)))
    return false;
  config->newLog = false;
  return WriteConfig(*config);
}

// Call after opening the card: it can be another one, or have a changed file
void ReloadConfig(void)
{
  portENTER_CRITICAL(&ConfigLock);
  Loaded = false;
  portEXIT_CRITICAL(&ConfigLock);
}

// Called by PowerLogTask while the card works: reads the file, or saves it when the config page asked for that
bool ConfigStep(bool totalKnown, uint32_t loggedSeconds)
{
  Config config;
  bool renamed = false;
  portENTER_CRITICAL(&ConfigLock);
  bool load = !Loaded;
  bool save = Loaded && Save == ASKED && (Kind != NEW_LOG || totalKnown);
  SaveKind kind = Kind;
  bool newTubes = NewTubes, newPickup = NewPickup;
  if (save) {
    Save = WRITING;
    config = kind == NEW_LOG ? Current : Wanted;
  }
  portEXIT_CRITICAL(&ConfigLock);
  if (!load && !save)
    return false;

  bool ok;
  if (load) {
    ok = ReadConfig(&config);
    if (ok && config.setupPassword[0] == 0) {
      MakeSetupPassword(&config);
      ok = WriteConfig(config);
    }
    if (ok && config.newLog)            // the power was cut while starting a new log
      ok = renamed = FinishNewLog(&config);
  } else if (kind == NEW_LOG) {
    // OLD_LOG alone fills the memory, so nothing could be logged since. An empty log doesn't replace it: remove it here, and
    // not in FinishNewLog(), which after a power cut would remove the log that has just been renamed
    uint32_t size;
    if (StorageRoom() == 0 && FileSize(POWER_LOG, &size) && size == 0)
      DeleteFile(OLD_LOG);
    uint32_t hours = (loggedSeconds + 1800) / 3600;
    config.tubeStartHours = newTubes ? 0 : min(config.tubeStartHours + hours, (uint32_t)MAX_START_HOURS);
    config.pickupStartHours = newPickup ? 0 : min(config.pickupStartHours + hours, (uint32_t)MAX_START_HOURS);
    config.newLog = true;
    ok = renamed = WriteConfig(config) && FinishNewLog(&config);
  } else {
    ok = kind == NETWORKS ? WriteWhole(WIFI_FILE, WantedNetworks) : WriteConfig(config);
  }
  portENTER_CRITICAL(&ConfigLock);
  if (ok && (load || kind != NETWORKS)) {
    Current = config;
    Loaded = true;
  }
  if (!ok && !load && kind == NEW_LOG)
    Loaded = false;                     // read the file again, and finish it when new_log=1 is in there
  if (save)
    Save = ok ? SAVED : FAILED;
  portEXIT_CRITICAL(&ConfigLock);
  return renamed;
}

bool GetConfig(Config *config)
{
  portENTER_CRITICAL(&ConfigLock);
  bool loaded = Loaded;
  *config = Current;
  portEXIT_CRITICAL(&ConfigLock);
  return loaded;
}

// Asks PowerLogTask to do one of the SaveKinds, normally done within a few hundredths of a second
static bool SaveAndWait(SaveKind kind, const Config *config, const char *networks, bool newTubes, bool newPickup)
{
  static SemaphoreHandle_t oneAtATime = xSemaphoreCreateMutex();    // the web server and loop() both come here
  struct Guard {
    Guard()  { xSemaphoreTake(oneAtATime, portMAX_DELAY); }
    ~Guard() { xSemaphoreGive(oneAtATime); }
  } guard;
  portENTER_CRITICAL(&ConfigLock);
  bool busy = Save == WRITING;          // from an earlier save that took too long
  portEXIT_CRITICAL(&ConfigLock);
  if (busy)
    return false;
  if (networks)                         // nothing reads this before Save = ASKED
    strlcpy(WantedNetworks, networks, sizeof(WantedNetworks));
  portENTER_CRITICAL(&ConfigLock);
  if (config)
    Wanted = *config;
  Kind = kind;
  NewTubes = newTubes;
  NewPickup = newPickup;
  Save = ASKED;
  portEXIT_CRITICAL(&ConfigLock);

  for (int i = 0; i < 100; i++) {       // 2 s at most
    vTaskDelay(pdMS_TO_TICKS(20));
    portENTER_CRITICAL(&ConfigLock);
    SaveState state = Save;
    portEXIT_CRITICAL(&ConfigLock);
    if (state == SAVED || state == FAILED)
      return state == SAVED;
  }
  portENTER_CRITICAL(&ConfigLock);
  if (Save == ASKED)
    Save = IDLE;                        // don't save it later after all
  portEXIT_CRITICAL(&ConfigLock);
  return false;
}

bool SaveConfig(const Config &config)
{
  return SaveAndWait(SETTINGS, &config, nullptr, false, false);
}

bool SaveNetworks(const char *text)
{
  return SaveAndWait(NETWORKS, nullptr, text, false, false);
}

bool StartNewLog(bool newTubes, bool newPickup)
{
  return SaveAndWait(NEW_LOG, nullptr, nullptr, newTubes, newPickup);
}
