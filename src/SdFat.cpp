#include "defines.h"

SdFat sd;
bool SdReady = false;     // also used in PowerLog.cpp: retry when false
// SD card on the hardware SPI bus (VSPI), with its own pins. Chip select not on GPIO2: that is a boot strapping
// pin, and the card pulling it high blocked uploads.
const uint8_t SD_MISO_PIN = 33;
const uint8_t SD_MOSI_PIN = 26;
const uint8_t SD_SCK_PIN  = 25;
const uint8_t SD_CHIP_SELECT_PIN = 32;

/*
 * The card is used by the power log task and by the web server task, and SdFat can't be used by two at once.
 * Every function below holds this lock while it uses the card.
 */
static SemaphoreHandle_t SdLock = xSemaphoreCreateMutex();
struct SdGuard {
  SdGuard()  { xSemaphoreTake(SdLock, portMAX_DELAY); }
  ~SdGuard() { xSemaphoreGive(SdLock); }
};

uint8_t MintoSD(void)
{
  SdGuard guard;
  SPI.begin(SD_SCK_PIN, SD_MISO_PIN, SD_MOSI_PIN, SD_CHIP_SELECT_PIN);

  if (!sd.begin(SD_CHIP_SELECT_PIN,SD_SCK_MHZ(10))) {
    // sd.begin() only finds a FAT volume through a partition table. Windows formats small cards without one
    // (the FAT volume then starts in sector 0), so when the card itself works, try that as well.
    if (sd.card()->errorCode() || !static_cast<FsVolume&>(sd).begin(sd.card(), true, 0)) {
      sd.initErrorPrint(&Serial);   // don't halt, the rest works fine without SD
      return 0;
    }
    Serial.println("SD card has no partition table, opened it anyway");
  }
  SdReady = true;
  return 1;
}

uint8_t AppendFile(const char *FileName, const char *Text)
{
    SdGuard guard;
    if (!SdReady)
        return 0;
    SdFile file;
    if (!file.open(FileName, O_RDWR | O_APPEND | O_CREAT)) {
        sd.errorPrint(F("open failed"));
        SdReady = false;        // card removed or broken: PowerLog.cpp retries MintoSD()
        return 0;
    }
    if (!file.print(Text)) {
        file.close();
        SdReady = false;
        return 0;
    }

    time_t rawtime = time(nullptr);
    struct tm ti;
    localtime_r(&rawtime, &ti);
    // The text is only really written to the card in timestamp() (which also sets the file date) and close()
    bool ok = true;
    if (TimeIsSet())        // without NTP time the clock says 1970, which the card can't store
        ok = file.timestamp(T_WRITE, ti.tm_year+1900, ti.tm_mon+1, ti.tm_mday, ti.tm_hour, ti.tm_min, ti.tm_sec);
    ok = file.close() && ok;    // always close, also after a failure
    if (!ok) {
        sd.errorPrint(F("write failed"));
        SdReady = false;
        return 0;
    }
    return 1;
}

// Writes Text over the start of the file. It doesn't empty the file first, so a power cut can't leave it empty
bool OverwriteFile(const char *FileName, const char *Text)
{
    SdGuard guard;
    if (!SdReady)
        return false;
    SdFile file;
    bool ok = file.open(FileName, O_RDWR | O_CREAT);
    if (ok) {
        ok = file.print(Text) == strlen(Text);
        ok = file.close() && ok;
    }
    if (!ok)
        SdReady = false;                // PowerLog.cpp retries MintoSD()
    return ok;
}

// True when the file is gone, also when it never existed
bool DeleteFile(const char *FileName)
{
    SdGuard guard;
    return SdReady && (!sd.exists(FileName) || sd.remove(FileName));
}

// Size of a file, 0 when it doesn't exist. Returns false when the card doesn't work
bool FileSize(const char *FileName, uint32_t *Size)
{
    SdGuard guard;
    *Size = 0;
    if (!SdReady)
        return false;
    cid_t cid;
    if (!sd.card()->readCID(&cid)) {    // ask the card itself: SdFat can answer from memory after the card is removed
        SdReady = false;                // PowerLog.cpp retries MintoSD()
        return false;
    }
    if (!sd.exists(FileName))
        return true;
    SdFile file;
    if (!file.open(FileName, O_RDONLY)) {
        SdReady = false;
        return false;
    }
    *Size = file.fileSize();
    file.close();
    return true;
}

// Reads at most Size bytes, starting at Offset. Returns the number of bytes read, or -1 on an error
int ReadFile(const char *FileName, uint32_t Offset, uint8_t *Buffer, size_t Size)
{
    SdGuard guard;
    if (!SdReady)
        return -1;
    SdFile file;
    int count = -1;
    if (file.open(FileName, O_RDONLY)) {
        if (file.seekSet(Offset))
            count = file.read(Buffer, Size);
        file.close();
    }
    if (count < 0)
        SdReady = false;                // PowerLog.cpp retries MintoSD()
    return count;
}
