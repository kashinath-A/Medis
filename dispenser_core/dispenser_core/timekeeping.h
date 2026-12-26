#pragma once
#include <stdint.h>

// Cached wall-clock snapshot. dayKey = month*32 + day (changes every day, used by the scheduler).
struct Clock { uint8_t hour, minute, second; uint16_t dayKey; };

void     timeInit();            // call once in setup()
void     timeUpdate();          // cache the current local time; call ~1 Hz
bool     timeValid();           // false after every power-up/reset until the first NTP sync succeeds
Clock    timeNow();             // cached value from the last timeUpdate()
void     timeNtpService();      // hourly sync, 30 min retry; call every second from loop(); never blocks
uint32_t timeSinceSyncSec();    // seconds since the last good sync (0xFFFFFFFF if none yet)
