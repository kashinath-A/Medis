#pragma once
#include <stdint.h>

enum class Screen : uint8_t { IDLE, SETUP, MEDICINE, TAKEN, MISSED };

struct DisplayInfo {
  Screen      screen;
  bool        timeValid;
  uint8_t     hour, minute, second;
  const char* status;      // IDLE: Wi-Fi state text
  const char* line1;       // IDLE: "Next ..."   SETUP: hotspot name   MEDICINE/TAKEN/MISSED: dose name, e.g. "LUNCH"
  const char* line2;       // SETUP: hotspot password
  uint8_t     compLeft;    // compartments still filled
  uint8_t     compTotal;   // compartments in the drum (6)
  float       ackFrac;     // MEDICINE: fraction of the acknowledge window left (1.0 -> 0.0); < 0 = unknown
  int16_t     ackSecs;     // MEDICINE: seconds left in that window; < 0 = unknown
};

void displayInit();
void displaySplash(uint32_t ms = 3600);     // arc-reactor power-up with "MEDIS" in the centre; blocking, call once at boot
void displayUpdate(const DisplayInfo& d);   // call every loop: non-blocking, redraws only what changed
