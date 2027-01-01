#include "defines.h"
#ifdef LOG_IN_FLASH           // the other boards use SdFat.cpp
#include <LittleFS.h>
#include <esp_partition.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

/*
 * The same functions as SdFat.cpp, for a board without an SD card: the files are in the memory of the board itself, in
 * the partition "log" (see partitions_log_in_flash.csv). LittleFS is made to survive a power cut during a write: a file
 * then keeps its old contents. SPIFFS is not used for this, because every upload of the web pages erases it.
 */
#define LOG_PARTITION "log"
#define LOG_FOLDER    "/log"

bool SdReady = false;
volatile bool SdPaused = true;    // every function below fails while this is true, without touching the memory

static SemaphoreHandle_t StoreLock = xSemaphoreCreateMutex();
struct StoreGuard {
  StoreGuard()  { xSemaphoreTake(StoreLock, portMAX_DELAY); }
  ~StoreGuard() { xSemaphoreGive(StoreLock); }
};

static String Path(const char *FileName)
{
  return String(LOG_FOLDER "/") + FileName;
}

static bool Exists(const char *FileName)
{
  struct stat info;
  return stat(Path(FileName).c_str(), &info) == 0;
}

/*
 * Writes Text at the end of the file, or in place of its contents. LittleFS makes the change final in fsync(), all of it
 * or nothing. This version ignores O_APPEND (it wrote over the start of the log), so go to the end here.
 */
static bool WriteText(const char *FileName, const char *Text, bool Append)
{
  int file = open(Path(FileName).c_str(), O_WRONLY | O_CREAT | (Append ? 0 : O_TRUNC), 0666);
  if (file < 0)
    return false;
  bool ok = !Append || lseek(file, 0, SEEK_END) >= 0;
  ok = ok && write(file, Text, strlen(Text)) == (ssize_t)strlen(Text);
  ok = ok && fsync(file) == 0;
  return close(file) == 0 && ok;
}

// True when the partition has been formatted before: LittleFS puts its name in one of the first two blocks
static bool WasFormatted(void)
{
  const esp_partition_t *partition =
    esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, LOG_PARTITION);
  if (!partition)
    return true;                  // wrong partition table: nothing to format
  for (uint32_t block = 0; block < 2; block++) {
    char name[8];
    if (esp_partition_read(partition, block * 4096 + 8, name, sizeof(name)) != ESP_OK ||
        memcmp(name, "littlefs", sizeof(name)) == 0)
      return true;
  }
  return false;
}

#ifdef SD_CHIP_SELECT_PIN         // a board without SD pins in defines.h never had a card
// Copies one file from the card, unless it is already here. Returns false when that failed
static bool CopyFromCard(SdFat &card, const char *FileName)
{
  static uint8_t buffer[512];
  if (Exists(FileName) || !card.exists(FileName))
    return true;
  SdFile from;
  unlink(LOG_FOLDER "/import.tmp");     // from an earlier try
  int to = open(LOG_FOLDER "/import.tmp", O_WRONLY | O_CREAT | O_TRUNC, 0666);
  bool ok = to >= 0 && from.open(FileName, O_RDONLY);
  uint32_t copied = 0;
  while (ok) {
    int count = from.read(buffer, sizeof(buffer));
    if (count == 0)
      break;
    ok = count > 0 && write(to, buffer, count) == count;
    copied += ok ? count : 0;
  }
  ok = ok && copied == from.fileSize() && fsync(to) == 0;
  from.close();
  if (to >= 0)
    ok = close(to) == 0 && ok;
  ok = ok && rename(LOG_FOLDER "/import.tmp", Path(FileName).c_str()) == 0;
  Serial.printf("%s %s from the SD card (%u bytes)\r\n", ok ? "Copied" : "Could not copy", FileName, (unsigned)copied);
  return ok;
}

/*
 * Moving from an SD card: while there is no WIFI_FILE yet, its files are copied from a card on the SD pins, if there is
 * one. The card itself is only read. WIFI_FILE goes last, so after a failure the next start tries again.
 */
static void ImportFromCard(void)
{
  static const char *const files[] = { POWER_LOG, RESTART_LOG, SESSION_FILE, CONFIG_FILE, WIFI_FILE };
  if (Exists(WIFI_FILE))
    return;
#ifdef SD_POWER_PIN
  pinMode(SD_POWER_PIN, OUTPUT);
  digitalWrite(SD_POWER_PIN, HIGH);
  delay(20);                    // let the card start
#endif
  SPI.begin(SD_SCK_PIN, SD_MISO_PIN, SD_MOSI_PIN, SD_CHIP_SELECT_PIN);
  SdFat *card = new SdFat;
  // The second part is for a card without a partition table, see SdFat.cpp
  if (card->begin(SD_CHIP_SELECT_PIN, SD_SCK_MHZ(10)) ||
      (card->card() && !card->card()->errorCode() && static_cast<FsVolume&>(*card).begin(card->card(), true, 0))) {
    for (const char *file : files)
      if (!CopyFromCard(*card, file))
        break;
  } else {
    Serial.println("No SD card to copy files from");
  }
  delete card;
  SPI.end();
#ifdef SD_POWER_PIN
  digitalWrite(SD_POWER_PIN, LOW);
#endif
}
#endif

uint8_t MintoSD(void)
{
  StoreGuard guard;
  if (SdPaused)
    return 0;
  if (!LittleFS.begin(false, LOG_FOLDER, 5, LOG_PARTITION)) {
    if (WasFormatted()) {         // don't throw the log away
      Serial.println("Can't open the memory for the log");
      return 0;
    }
    Serial.println("First start: formatting the memory for the log");
    if (!LittleFS.format() || !LittleFS.begin(false, LOG_FOLDER, 5, LOG_PARTITION))
      return 0;
  }
#ifdef SD_CHIP_SELECT_PIN
  if (!SdReady)
    ImportFromCard();
#endif
  SdReady = true;
  return 1;
}

uint32_t StorageSpace(void)
{
  static uint32_t space = 0;
  if (space == 0) {
    const esp_partition_t *partition =
      esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, LOG_PARTITION);
    space = partition ? partition->size - STORAGE_RESERVE : 0;
  }
  return space;
}

// Room for POWER_LOG and OLD_LOG, the only files that grow. The lock must be held
static uint32_t Room(void)
{
  uint32_t space = StorageSpace(), used = 0;
  for (const char *file : { POWER_LOG, OLD_LOG }) {
    struct stat info;
    if (stat(Path(file).c_str(), &info) == 0)
      used += (info.st_size + 4095) / 4096 * 4096;      // files use whole blocks
  }
  return used < space ? space - used : 0;
}

uint32_t StorageRoom(void)
{
  static uint32_t room = UINT32_MAX;    // the last one, for while the memory can't be used
  StoreGuard guard;
  if (SdReady && !SdPaused)
    room = Room();
  return room;
}

/*
 * After a failure PowerLog.cpp calls MintoSD() again. A full memory is not a failure: that would also stop the downloads
 * and the config page, and a new log could not be started any more. So the text is skipped then.
 */
uint8_t AppendFile(const char *FileName, const char *Text)
{
  StoreGuard guard;
  if (!SdReady || SdPaused)
    return 0;
  if (Room() == 0) {
    Serial.printf("The memory is full, not written to %s: %s", FileName, Text);
    return 1;
  }
  SdReady = WriteText(FileName, Text, true);
  return SdReady;
}

bool OverwriteFile(const char *FileName, const char *Text)
{
  StoreGuard guard;
  if (!SdReady || SdPaused)
    return false;
  SdReady = WriteText(FileName, Text, false);
  return SdReady;
}

// True when the file is gone, also when it never existed
bool DeleteFile(const char *FileName)
{
  StoreGuard guard;
  return SdReady && !SdPaused && (!Exists(FileName) || unlink(Path(FileName).c_str()) == 0);
}

// Replaces a file that already has the new name
bool RenameFile(const char *From, const char *To)
{
  StoreGuard guard;
  if (!SdReady || SdPaused)
    return false;
  SdReady = rename(Path(From).c_str(), Path(To).c_str()) == 0;
  return SdReady;
}

// Size of a file, 0 when it doesn't exist. Returns false when the memory doesn't work
bool FileSize(const char *FileName, uint32_t *Size)
{
  StoreGuard guard;
  *Size = 0;
  if (!SdReady || SdPaused)
    return false;
  struct stat info;
  if (stat(Path(FileName).c_str(), &info) == 0)
    *Size = info.st_size;
  return true;
}

// Reads at most Size bytes, starting at Offset. Returns the number of bytes read, or -1 on an error
int ReadFile(const char *FileName, uint32_t Offset, uint8_t *Buffer, size_t Size)
{
  StoreGuard guard;
  if (!SdReady || SdPaused)
    return -1;
  int file = open(Path(FileName).c_str(), O_RDONLY);
  if (file < 0)
    return -1;
  int count = lseek(file, Offset, SEEK_SET) < 0 ? -1 : read(file, Buffer, Size);
  close(file);
  return count;
}
#endif
