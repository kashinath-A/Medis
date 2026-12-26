#include "wifi_setup.h"
#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <Preferences.h>

// ---------- settings ----------
static const char*    AP_PASS            = "dispense123";   // >= 8 chars; change it and print it on the device label
static const uint32_t CONNECT_TIMEOUT_MS = 20000;
static const uint32_t PORTAL_TIMEOUT_MS  = 10UL * 60 * 1000; // only when a saved network exists
static const IPAddress AP_IP(192, 168, 4, 1);

enum class WS : uint8_t { OFFLINE, CONNECTING, ONLINE, PORTAL };

static Preferences prefs;
static WebServer   server(80);
static DNSServer   dns;
static WS          state_ = WS::OFFLINE;
static String      ssid_, pass_;            // active (saved) credentials
static String      candSsid_, candPass_;    // entered in the portal, saved only after a successful connect
static String      apName_, netOptions_, lastMsg_;
static uint32_t    tState_ = 0, pendingAt_ = 0;
static bool        pending_ = false, fromPortal_ = false, routesSet_ = false;

// ---------- helpers ----------
static String esc(const String& s) {
  String o;
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == '&') o += "&amp;"; else if (c == '<') o += "&lt;";
    else if (c == '>') o += "&gt;"; else if (c == '"') o += "&quot;"; else o += c;
  }
  return o;
}

static void scan() {                                    // blocking ~2-4 s: only when the portal opens or on "Rescan"
  int n = WiFi.scanNetworks();
  netOptions_ = "";
  for (int i = 0; i < n; i++) {
    String s = WiFi.SSID(i);
    if (!s.length()) continue;
    netOptions_ += "<option value=\"" + esc(s) + "\">" + esc(s) + " (" + String(WiFi.RSSI(i)) + " dBm)</option>";
  }
  WiFi.scanDelete();
}

static void redirectHome() {
  server.sendHeader("Location", "http://192.168.4.1/", true);
  server.send(302, "text/plain", "");
}

// ---------- web handlers ----------
static void handleRoot() {
  String h = F("<!doctype html><html><head><meta name=viewport content='width=device-width,initial-scale=1'>"
               "<title>Dispenser Wi-Fi</title></head><body style='font-family:sans-serif;max-width:420px;margin:20px auto;padding:0 12px'>"
               "<h2>Dispenser Wi-Fi setup</h2>");
  if (lastMsg_.length()) h += "<p style='color:#b00'>" + esc(lastMsg_) + "</p>";
  h += F("<form method=POST action=/save><label>Network</label><br>"
         "<select name=ssid style='width:100%;padding:8px'>");
  h += netOptions_;
  h += F("</select><br><br><label>Or type a name (hidden network)</label><br>"
         "<input name=manual style='width:100%;padding:8px'><br><br>"
         "<label>Password</label><br><input name=pass type=password style='width:100%;padding:8px'><br><br>"
         "<button style='padding:10px 16px'>Connect</button></form><p><a href=/rescan>Rescan networks</a></p></body></html>");
  server.send(200, "text/html", h);
}

static void handleRescan() { scan(); redirectHome(); }

static void handleSave() {
  String s = server.arg("manual"); s.trim();
  if (!s.length()) s = server.arg("ssid");
  if (!s.length()) { lastMsg_ = "Pick or type a network name."; redirectHome(); return; }
  candSsid_ = s; candPass_ = server.arg("pass");
  server.send(200, "text/html",
    "<html><body style='font-family:sans-serif;max-width:420px;margin:20px auto;padding:0 12px'>"
    "<h3>Connecting to " + esc(s) + "...</h3><p>This setup network will disappear. "
    "If it comes back after about 30 s, the password was wrong: reconnect to <b>" + esc(apName_) + "</b> and try again.</p></body></html>");
  pending_ = true; pendingAt_ = millis() + 1500;        // let the response reach the phone before the AP goes down
}

// ---------- mode switching ----------
static void stopPortal() {
  server.stop(); dns.stop(); WiFi.softAPdisconnect(true);
}

static void startStation(bool fromPortal) {
  fromPortal_ = fromPortal;
  stopPortal();
  WiFi.mode(WIFI_STA);
  if (fromPortal) WiFi.begin(candSsid_.c_str(), candPass_.c_str());
  else            WiFi.begin(ssid_.c_str(), pass_.c_str());
  state_ = WS::CONNECTING; tState_ = millis();
}

static void startPortal() {
  WiFi.disconnect();
  WiFi.mode(WIFI_AP_STA);
  scan();                                               // scan first, while no client is attached yet
  WiFi.softAPConfig(AP_IP, AP_IP, IPAddress(255, 255, 255, 0));
  WiFi.softAP(apName_.c_str(), AP_PASS);
  dns.start(53, "*", AP_IP);                            // every hostname -> us: phones pop up the setup page
  if (!routesSet_) {
    server.on("/", handleRoot);
    server.on("/save", HTTP_POST, handleSave);
    server.on("/rescan", handleRescan);
    server.onNotFound(redirectHome);                    // captive-portal probes (/generate_204, /hotspot-detect.html...)
    routesSet_ = true;
  }
  server.begin();
  pending_ = false;
  state_ = WS::PORTAL; tState_ = millis();
}

// ---------- public API ----------
void wifiSetupInit() {
  prefs.begin("wifi", false);
  ssid_ = prefs.getString("ssid", "");
  pass_ = prefs.getString("pass", "");
  char b[24];
  snprintf(b, sizeof b, "Dispenser-%04X", (unsigned)((ESP.getEfuseMac() >> 32) & 0xFFFF));
  apName_ = b;
  WiFi.persistent(false);                               // we manage credentials ourselves
  WiFi.setAutoReconnect(true);
  if (ssid_.length()) startStation(false); else startPortal();
}

void wifiSetupUpdate() {
  uint32_t now = millis();
  switch (state_) {
    case WS::PORTAL:
      dns.processNextRequest();
      server.handleClient();
      if (pending_ && (int32_t)(now - pendingAt_) >= 0) { pending_ = false; startStation(true); }
      else if (ssid_.length() && now - tState_ > PORTAL_TIMEOUT_MS) startStation(false);   // give up, retry saved network
      break;

    case WS::CONNECTING:
      if (WiFi.status() == WL_CONNECTED) {
        if (fromPortal_) {                              // save only credentials that actually worked
          ssid_ = candSsid_; pass_ = candPass_;
          prefs.putString("ssid", ssid_); prefs.putString("pass", pass_);
        }
        lastMsg_ = ""; state_ = WS::ONLINE;
      } else if (now - tState_ > CONNECT_TIMEOUT_MS) {
        if (fromPortal_) { lastMsg_ = "Could not connect. Check the password and try again."; startPortal(); }
        else state_ = WS::OFFLINE;                      // saved network down: keep auto-reconnecting in the background
      }
      break;

    case WS::ONLINE:  if (WiFi.status() != WL_CONNECTED) state_ = WS::OFFLINE; break;
    case WS::OFFLINE: if (WiFi.status() == WL_CONNECTED) state_ = WS::ONLINE;  break;
  }
}

void wifiSetupStartPortal() { if (state_ != WS::PORTAL) startPortal(); }

void wifiSetupForget() {
  prefs.remove("ssid"); prefs.remove("pass");
  ssid_ = ""; pass_ = "";
  startPortal();
}

bool wifiSetupOnline()       { return state_ == WS::ONLINE; }
bool wifiSetupPortalActive() { return state_ == WS::PORTAL; }
const char* wifiSetupApName(){ return apName_.c_str(); }
const char* wifiSetupApPass(){ return AP_PASS; }
const char* wifiSetupStatus() {
  switch (state_) {
    case WS::PORTAL:     return "PORTAL";
    case WS::CONNECTING: return "CONNECTING";
    case WS::ONLINE:     return "ONLINE";
    default:             return "OFFLINE";
  }
}
