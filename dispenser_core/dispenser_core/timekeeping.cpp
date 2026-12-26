#include "timekeeping.h"
#include "config.h"
#include <Arduino.h>
#include <WiFi.h>
#include <time.h>

// Works on both old (1.0.x) and new (2.x / 3.x) ESP32 Arduino cores.
#if __has_include("esp_sntp.h")
  #include "esp_sntp.h"                  // core 2.x / 3.x: SNTP sync callback available
  #define SNTP_HAS_CALLBACK 1
#else
  #include "lwip/apps/sntp.h"            // core 1.0.x: no callback, fresh syncs can't be verified
  #define SNTP_HAS_CALLBACK 0
#endif

static Clock         now_ = {0, 0, 0, 0};
static bool          valid_ = false;         // true only after a successful NTP sync since boot
static bool          syncing_ = false;       // an NTP attempt is in flight
static bool          bootClockSet_ = false;  // system clock already looked valid at boot (old core only)
static uint32_t      nextSyncMs_ = 0;        // millis() deadline for the next attempt (0 = due at boot)
static uint32_t      attemptMs_ = 0, lastSyncMs_ = 0;
static bool          everSynced_ = false;
static volatile bool gotTime_ = false;       // set by the SNTP callback (new cores)

#if TIME_DEBUG
  #define TLOG(...) Serial.printf(__VA_ARGS__)
#else
  #define TLOG(...)
#endif

static bool clockIsSet() { return time(nullptr) > 1700000000; }   // after Nov 2023 => not the 1970 default

#if SNTP_HAS_CALLBACK
static void onTimeSync(struct timeval*) { gotTime_ = true; }
#endif

// Did the attempt that started at attemptMs_ succeed?
static bool syncOk(uint32_t now) {
#if SNTP_HAS_CALLBACK
  return gotTime_;
#else
  // Old core, no callback. If the clock was unset at boot, the jump away from 1970 is a real sync.
  // Otherwise (later hourly syncs) we can't verify, so count it as done after 3 s once the request had time to finish.
  if (!clockIsSet()) return false;
  return (valid_ || bootClockSet_) ? (now - attemptMs_ > 3000) : true;
#endif
}

void timeInit() {
#if SNTP_HAS_CALLBACK
  sntp_set_time_sync_notification_cb(onTimeSync);
#else
  bootClockSet_ = clockIsSet();
#endif
  TLOG("[time] ESP32 internal clock: untrusted until the first NTP sync\n");
}

void timeUpdate() {
  time_t t = time(nullptr);
  struct tm tm;
  localtime_r(&t, &tm);
  now_.hour = tm.tm_hour; now_.minute = tm.tm_min; now_.second = tm.tm_sec;
  now_.dayKey = (tm.tm_mon + 1) * 32 + tm.tm_mday;
}

bool  timeValid() { return valid_; }
Clock timeNow()   { return now_; }

uint32_t timeSinceSyncSec() { return everSynced_ ? (millis() - lastSyncMs_) / 1000 : 0xFFFFFFFFu; }

void timeNtpService() {
  uint32_t now = millis();

  if (syncing_) {                                              // attempt in flight: wait for success or timeout
    if (syncOk(now)) {
      gotTime_ = false; sntp_stop(); syncing_ = false;
      valid_ = true; everSynced_ = true; lastSyncMs_ = now;
      nextSyncMs_ = now + NTP_INTERVAL_MS;
      TLOG("[time] NTP sync OK, next in %lu min\n", (unsigned long)(NTP_INTERVAL_MS / 60000));
    } else if (now - attemptMs_ > NTP_ATTEMPT_TIMEOUT_MS) {
      sntp_stop(); syncing_ = false;
      uint32_t retry = valid_ ? NTP_RETRY_MS : NTP_RETRY_UNSET_MS;
      nextSyncMs_ = now + retry;
      TLOG("[time] NTP no reply, retry in %lu s\n", (unsigned long)(retry / 1000));
    }
    return;
  }

  if ((int32_t)(now - nextSyncMs_) < 0) return;                // not due yet (millis rollover-safe)

  uint32_t retry = valid_ ? NTP_RETRY_MS : NTP_RETRY_UNSET_MS;
  if (WiFi.status() != WL_CONNECTED) {                         // Wi-Fi not found: recheck later
    TLOG("[time] sync skipped: no Wi-Fi, retry in %lu s\n", (unsigned long)(retry / 1000));
    nextSyncMs_ = now + retry;
    return;
  }

  gotTime_ = false;
  configTime(TZ_OFFSET_SEC, 0, "pool.ntp.org", "time.google.com");   // sets timezone + sends a fresh NTP request
  syncing_ = true; attemptMs_ = now;
}
