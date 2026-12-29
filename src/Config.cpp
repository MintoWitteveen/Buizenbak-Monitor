#include "defines.h"

/*
 * The settings that can be changed on the config page. They are in CONFIG_FILE on the SD card, one per line: name=value
 * PowerLogTask does all reading and writing, in ConfigStep(). The web server only uses the copy in memory and asks for
 * a save, because only PowerLogTask writes to the card.
 * To add a setting: add it to struct Config, ReadConfig(), WriteConfig(), the /config route and data/config.html.
 */
enum SaveState { IDLE, ASKED, WRITING, SAVED, FAILED };

static portMUX_TYPE ConfigLock = portMUX_INITIALIZER_UNLOCKED;    // guards everything below
static Config    Current;
static Config    Wanted;                // to be saved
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
  }
  return true;
}

static bool WriteConfig(const Config &config)
{
  uint32_t oldSize;
  if (!FileSize(CONFIG_FILE, &oldSize))
    return false;
  String text = String("tube_start_hours=") + config.tubeStartHours +
                "\r\npickup_start_hours=" + config.pickupStartHours + "\r\npickup_name=" + config.pickupName +
                "\r\nlog_lines=" + config.logLines +
                "\r\npassword=" + config.password + "\r\n";
  while (text.length() < oldSize && text.length() < 512)    // OverwriteFile() doesn't shorten the file: blank out the old end
    text += ' ';
  return OverwriteFile(CONFIG_FILE, text.c_str());
}

// Call after opening the card: it can be another one, or have a changed file
void ReloadConfig(void)
{
  portENTER_CRITICAL(&ConfigLock);
  Loaded = false;
  portEXIT_CRITICAL(&ConfigLock);
}

// Called by PowerLogTask while the card works: reads the file, or saves it when the config page asked for that
void ConfigStep(void)
{
  Config config;
  portENTER_CRITICAL(&ConfigLock);
  bool load = !Loaded;
  bool save = Loaded && Save == ASKED;
  if (save) {
    Save = WRITING;
    config = Wanted;
  }
  portEXIT_CRITICAL(&ConfigLock);
  if (!load && !save)
    return;

  bool ok = load ? ReadConfig(&config) : WriteConfig(config);
  portENTER_CRITICAL(&ConfigLock);
  if (ok) {
    Current = config;
    Loaded = true;
  }
  if (save)
    Save = ok ? SAVED : FAILED;
  portEXIT_CRITICAL(&ConfigLock);
}

bool GetConfig(Config *config)
{
  portENTER_CRITICAL(&ConfigLock);
  bool loaded = Loaded;
  *config = Current;
  portEXIT_CRITICAL(&ConfigLock);
  return loaded;
}

// For the web server: PowerLogTask saves it, normally within a few hundredths of a second
bool SaveConfig(const Config &config)
{
  portENTER_CRITICAL(&ConfigLock);
  bool busy = Save == WRITING;          // from an earlier save that took too long
  if (!busy) {
    Wanted = config;
    Save = ASKED;
  }
  portEXIT_CRITICAL(&ConfigLock);
  if (busy)
    return false;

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
