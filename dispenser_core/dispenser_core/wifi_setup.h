#pragma once
#include <stdint.h>

// Wi-Fi provisioning: ESP32 hosts a setup hotspot + captive web page, user picks the home network,
// credentials are saved in NVS, then the ESP connects as a normal station.

void        wifiSetupInit();           // call once in setup(): saved creds -> connect; none -> open portal
void        wifiSetupUpdate();         // call every loop (NOT while the stepper is moving)
void        wifiSetupStartPortal();    // e.g. long-press of the button
void        wifiSetupForget();         // erase saved network and reopen the portal
bool        wifiSetupOnline();         // connected to the router
bool        wifiSetupPortalActive();   // setup hotspot is up (show "Join <name>" on the OLED)
const char* wifiSetupStatus();         // "PORTAL" | "CONNECTING" | "ONLINE" | "OFFLINE"
const char* wifiSetupApName();         // e.g. "Dispenser-A1B2"
const char* wifiSetupApPass();         // setup hotspot password (for the display)
