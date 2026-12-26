/*
  MEDIS - core firmware: Wi-Fi setup hotspot + timekeeping + 1.44" TFT display   (not yet bench-tested)
  Folder name must be: dispenser_core   (all files in this folder compile into ONE firmware)

    dispenser_core.ino   setup()/loop() only
    config.h             display pins/panel type + time constants
    wifi_setup.h/.cpp    the product first hosts a hotspot "Dispenser-XXXX"; the user joins it with a phone, picks the
                         home Wi-Fi on the page that opens, the device saves it and connects. Later boots connect directly.
    timekeeping.h/.cpp   ESP32 internal clock + hourly NTP sync (30 min retry), non-blocking
    display.h/.cpp       1.44" 128x128 ST7735 TFT: arc-reactor splash (MEDIS), clock, Wi-Fi setup screen,
                         medicine-time animation, TAKEN / MISSED animations

  Libraries: Adafruit GFX Library, Adafruit ST7735 and ST7789 Library (+ Adafruit BusIO).
  Serial (115200): 'f' = forget saved Wi-Fi and reopen the hotspot, 'p' = open the hotspot now.
                   TEMPORARY display demos (the dispense state machine will drive these later):
                   'm' = toggle the medicine-time animation (15 min countdown), 't' = TAKEN, 'x' = MISSED.
*/
#include <Arduino.h>
#include "config.h"
#include "display.h"
#include "wifi_setup.h"
#include "timekeeping.h"

static bool     demoMedicine = false;             // temporary triggers until the dispense state machine exists
static uint32_t demoStartMs = 0, resultUntil = 0;
static Screen   resultScreen = Screen::TAKEN;
static const uint8_t DRUM_COMPARTMENTS = 6;       // placeholder until the carousel module provides the real count

void setup() {
  Serial.begin(115200);
  delay(300);
  displayInit();
  displaySplash();                                // arc reactor + MEDIS (~3.6 s); stays on screen during the Wi-Fi scan
  timeInit();
  wifiSetupInit();                                // saved network -> connect; none -> open the setup hotspot
}

void loop() {
  wifiSetupUpdate();                              // every loop: portal handling, reconnect tracking

  if (Serial.available()) {
    char c = Serial.read();
    if (c == 'f') { Serial.println("forget saved Wi-Fi + open hotspot"); wifiSetupForget(); }
    if (c == 'p') { Serial.println("open hotspot");                      wifiSetupStartPortal(); }
    if (c == 'm') { demoMedicine = !demoMedicine; demoStartMs = millis(); Serial.printf("medicine animation: %s\n", demoMedicine ? "ON" : "OFF"); }
    if (c == 't') { demoMedicine = false; resultScreen = Screen::TAKEN;  resultUntil = millis() + 3500; }
    if (c == 'x') { demoMedicine = false; resultScreen = Screen::MISSED; resultUntil = millis() + 3500; }
  }

  static uint32_t t = 0;
  if (millis() - t >= 1000) {                     // 1 Hz: cache time, run the NTP policy, print status
    t = millis();
    timeUpdate();
    timeNtpService();                             // returns immediately unless a sync is due / in flight
    Clock c = timeNow();
    if (timeValid())
      Serial.printf("%02d:%02d:%02d  valid=1  lastSync=%lus ago  wifi=%s\n",
                    c.hour, c.minute, c.second, (unsigned long)timeSinceSyncSec(), wifiSetupStatus());
    else
      Serial.printf("--:--:--  valid=0 (waiting for NTP)  wifi=%s\n", wifiSetupStatus());
  }

  Clock c = timeNow();
  DisplayInfo d;
  bool showResult = (int32_t)(resultUntil - millis()) > 0;
  d.screen = showResult ? resultScreen
           : demoMedicine ? Screen::MEDICINE
           : (wifiSetupPortalActive() ? Screen::SETUP : Screen::IDLE);
  d.timeValid = timeValid();
  d.hour = c.hour; d.minute = c.minute; d.second = c.second;
  d.status = wifiSetupStatus();
  d.compLeft = DRUM_COMPARTMENTS; d.compTotal = DRUM_COMPARTMENTS;
  d.ackFrac = -1; d.ackSecs = -1; d.line2 = "";
  if (d.screen == Screen::SETUP)         { d.line1 = wifiSetupApName(); d.line2 = wifiSetupApPass(); }
  else if (d.screen == Screen::MEDICINE) {
    int left = 900 - (int)((millis() - demoStartMs) / 1000);        // demo: 15 min acknowledge window
    if (left < 0) left = 0;
    d.line1 = "LUNCH"; d.ackSecs = left; d.ackFrac = left / 900.0f;
  }
  else if (d.screen == Screen::TAKEN || d.screen == Screen::MISSED) d.line1 = "LUNCH";
  else d.line1 = timeValid() ? "Next dose: not set" : "Waiting for time sync";
  displayUpdate(d);                               // cheap when nothing changed; animation frames only on the medicine screen
}
