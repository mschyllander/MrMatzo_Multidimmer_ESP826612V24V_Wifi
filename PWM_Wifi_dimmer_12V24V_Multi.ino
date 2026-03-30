#include <ESP8266WiFi.h>
#include <EEPROM.h>
#include <DNSServer.h>
#include <LittleFS.h>
#include <ArduinoOTA.h>
#include <ArduinoJson.h>
#include <ESPAsyncTCP.h>
#include <ESPAsyncWebServer.h>

/*
  area51 Multidimmer - By Mr.Matzo - (C)opyright 2026 matsarlemark@gmail.com
  -----------------------------------
  - CH1 PWM on D5
  - CH2 PWM on D6
  - RGB indicator playground in web UI controls real hardware LED
  - Simple, stable, direct PWM writes (no fade, no auto-override)

  Indicator RGB:
    static const int LED_R_PIN = D0;
    static const int LED_G_PIN = D1;
    static const int LED_B_PIN = D3;
  Manual playground supports 3 fixed brightness levels: low / med / high.

  If the LED turns on when it should be off, change:
    static const bool LED_ACTIVE_HIGH = true;
  to false. 
*/

// ---------- AP / WiFi ----------
static const char* AP_SSID = "area51-setup";
static const char* AP_PASS = "12345678";

// ---------- EEPROM ----------
static const int EEPROM_SIZE = 512;
static const uint32_t MAGIC = 0xA51A51A5;
static const int MAGIC_ADDR = 0;
static const int SSID_ADDR  = 4;
static const int PASS_ADDR  = 36;
static const int SSID_LEN   = 32;
static const int PASS_LEN   = 64;

// ---------- PWM ----------
static const int PWM1_PIN = D5;   // CH1 / 12V
static const int PWM2_PIN = D6;   // CH2 / 24V
static const int PWM_FREQ_HZ = 25000;
static const int PWM_RANGE = 1023;
static const bool PWM1_INVERT = false;
static const bool PWM2_INVERT = false;

// ---------- RGB indicator ----------
static const int LED_R_PIN = D0;
static const int LED_G_PIN = D1;
static const int LED_B_PIN = D3;
static const bool LED_ACTIVE_HIGH = true;

// ---------- status LED behavior ----------
static const unsigned long STATUS_BLINK_MS = 450;
static const unsigned long TX_PULSE_MS = 120;

DNSServer dnsServer;
AsyncWebServer server(80);
AsyncWebSocket ws("/ws");

enum ControlSource : uint8_t { SRC_NONE = 0, SRC_WEB = 1 };
enum LedMode : uint8_t { LED_MODE_AUTO = 0, LED_MODE_OFF, LED_MODE_RED, LED_MODE_GREEN, LED_MODE_BLUE };
enum LedLevel : uint8_t { LED_LVL_LOW = 0, LED_LVL_MED, LED_LVL_HIGH };

enum ErrorCode : uint8_t {
  A51_ERR_OK = 0,
  A51_ERR_NO_CREDS = 1,
  A51_ERR_WIFI_TIMEOUT = 2,
  A51_ERR_FS = 3
};

static bool g_staMode = false;
static ErrorCode g_error = A51_ERR_OK;
static ControlSource g_lastSource = SRC_NONE;

static uint8_t g_ch1Pct = 0;
static uint8_t g_ch2Pct = 0;

static LedMode g_ledMode = LED_MODE_AUTO;
static LedLevel g_ledLevel = LED_LVL_HIGH;
static bool g_ledBlink = false;
static unsigned long g_ledBlinkMs = 450;
static bool g_ledBlinkPhase = true;
static unsigned long g_ledLastBlinkMs = 0;
static unsigned long g_txPulseUntilMs = 0;

static bool g_wsDirty = true;
static unsigned long g_lastWsStateMs = 0;
static unsigned long g_lastStatusBlinkMs = 0;
static bool g_statusBlinkPhase = false;

static inline uint16_t pctToRaw(int pct) {
  pct = constrain(pct, 0, 100);
  return (uint16_t)((pct * PWM_RANGE + 50) / 100);
}

static void setError(ErrorCode e) {
  if (g_error != e) {
    g_error = e;
    g_wsDirty = true;
  }
}

static void pulseTx() {
  g_txPulseUntilMs = millis() + TX_PULSE_MS;
  g_wsDirty = true;
}

static uint16_t ledLevelToRaw(LedLevel lvl) {
  switch (lvl) {
    case LED_LVL_LOW: return 160;
    case LED_LVL_MED: return 520;
    default: return PWM_RANGE;
  }
}

static void writeLedPwmRaw(int pin, uint16_t raw) {
  raw = constrain((int)raw, 0, PWM_RANGE);
  analogWrite(pin, LED_ACTIVE_HIGH ? raw : (PWM_RANGE - raw));
}

static void rgbSetRaw(uint16_t r, uint16_t g, uint16_t b) {
  writeLedPwmRaw(LED_R_PIN, r);
  writeLedPwmRaw(LED_G_PIN, g);
  writeLedPwmRaw(LED_B_PIN, b);
}

static void rgbAllOff() {
  rgbSetRaw(0, 0, 0);
}

static const char* sourceName(ControlSource s) {
  switch (s) {
    case SRC_WEB: return "web";
    default: return "none";
  }
}

static const char* errorName(ErrorCode e) {
  switch (e) {
    case A51_ERR_OK: return "OK";
    case A51_ERR_NO_CREDS: return "NO_CREDS";
    case A51_ERR_WIFI_TIMEOUT: return "WIFI_TIMEOUT";
    case A51_ERR_FS: return "FS_ERROR";
    default: return "UNKNOWN";
  }
}

static const char* ledModeName(LedMode m) {
  switch (m) {
    case LED_MODE_OFF: return "off";
    case LED_MODE_RED: return "red";
    case LED_MODE_GREEN: return "green";
    case LED_MODE_BLUE: return "blue";
    default: return "auto";
  }
}

static const char* ledLevelName(LedLevel l) {
  switch (l) {
    case LED_LVL_LOW: return "low";
    case LED_LVL_MED: return "med";
    default: return "high";
  }
}

static LedMode ledModeFromString(String s) {
  s.toLowerCase();
  if (s == "off") return LED_MODE_OFF;
  if (s == "red") return LED_MODE_RED;
  if (s == "green") return LED_MODE_GREEN;
  if (s == "blue") return LED_MODE_BLUE;
  return LED_MODE_AUTO;
}

static LedLevel ledLevelFromString(String s) {
  s.toLowerCase();
  if (s == "low") return LED_LVL_LOW;
  if (s == "med" || s == "medium" || s == "mid") return LED_LVL_MED;
  return LED_LVL_HIGH;
}

static void writePwmOutputs() {
  uint16_t raw1 = pctToRaw(g_ch1Pct);
  uint16_t raw2 = pctToRaw(g_ch2Pct);
  analogWrite(PWM1_PIN, PWM1_INVERT ? (PWM_RANGE - raw1) : raw1);
  analogWrite(PWM2_PIN, PWM2_INVERT ? (PWM_RANGE - raw2) : raw2);
}

static void setChPct(uint8_t ch, uint8_t pct, ControlSource src) {
  pct = constrain((int)pct, 0, 100);
  if (ch == 1) g_ch1Pct = pct;
  if (ch == 2) g_ch2Pct = pct;
  g_lastSource = src;
  writePwmOutputs();
  pulseTx();
  g_wsDirty = true;
}

static void setLedSandbox(LedMode mode, LedLevel level, bool blink, unsigned long blinkMs) {
  g_ledMode = mode;
  g_ledLevel = level;
  g_ledBlink = blink;
  g_ledBlinkMs = constrain((int)blinkMs, 80, 2000);
  g_ledLastBlinkMs = millis();
  g_ledBlinkPhase = true;
  g_wsDirty = true;
}

static void updateStatusBlink() {
  unsigned long now = millis();
  if (now - g_lastStatusBlinkMs >= STATUS_BLINK_MS) {
    g_lastStatusBlinkMs = now;
    g_statusBlinkPhase = !g_statusBlinkPhase;
  }
}

static void updateLed() {
  unsigned long now = millis();

  if (g_ledMode != LED_MODE_AUTO) {
    if (g_ledBlink && now - g_ledLastBlinkMs >= g_ledBlinkMs) {
      g_ledLastBlinkMs = now;
      g_ledBlinkPhase = !g_ledBlinkPhase;
      g_wsDirty = true;
    }

    if (g_ledBlink && !g_ledBlinkPhase) {
      rgbAllOff();
      return;
    }

    uint16_t raw = ledLevelToRaw(g_ledLevel);
    switch (g_ledMode) {
      case LED_MODE_RED:   rgbSetRaw(raw, 0, 0); break;
      case LED_MODE_GREEN: rgbSetRaw(0, raw, 0); break;
      case LED_MODE_BLUE:  rgbSetRaw(0, 0, raw); break;
      case LED_MODE_OFF:   rgbAllOff(); break;
      default:             rgbAllOff(); break;
    }
    return;
  }

  bool staConnected = (g_staMode && WiFi.status() == WL_CONNECTED);

  if (now < g_txPulseUntilMs) {
    rgbSetRaw(0, 0, PWM_RANGE);
    return;
  }

  if (!staConnected || g_error != A51_ERR_OK) {
    updateStatusBlink();
    rgbSetRaw(g_statusBlinkPhase ? PWM_RANGE : 0, 0, 0);
    return;
  }

  rgbSetRaw(0, PWM_RANGE, 0);
}

static void eepromWriteString(int addr, int maxLen, const String& s) {
  int n = (int)s.length();
  if (n > maxLen - 1) n = maxLen - 1;
  for (int i = 0; i < n; i++) EEPROM.write(addr + i, (uint8_t)s[i]);
  EEPROM.write(addr + n, 0);
  for (int i = n + 1; i < maxLen; i++) EEPROM.write(addr + i, 0);
}

static String eepromReadString(int addr, int maxLen) {
  char buf[80];
  int n = 0;
  for (; n < maxLen; n++) {
    uint8_t b = EEPROM.read(addr + n);
    if (b == 0) break;
    buf[n] = (char)b;
  }
  buf[n] = 0;
  return String(buf);
}

static bool loadCredentials(String& ssidOut, String& passOut) {
  uint32_t m = 0;
  EEPROM.get(MAGIC_ADDR, m);
  if (m != MAGIC) return false;
  String ssid = eepromReadString(SSID_ADDR, SSID_LEN);
  String pass = eepromReadString(PASS_ADDR, PASS_LEN);
  ssid.trim();
  if (ssid.length() == 0) return false;
  ssidOut = ssid;
  passOut = pass;
  return true;
}

static void saveCredentials(const String& ssid, const String& pass) {
  EEPROM.put(MAGIC_ADDR, MAGIC);
  eepromWriteString(SSID_ADDR, SSID_LEN, ssid);
  eepromWriteString(PASS_ADDR, PASS_LEN, pass);
  EEPROM.commit();
}

static void clearCredentials() {
  uint32_t zero = 0;
  EEPROM.put(MAGIC_ADDR, zero);
  for (int i = SSID_ADDR; i < PASS_ADDR + PASS_LEN; i++) EEPROM.write(i, 0);
  EEPROM.commit();
}

static String htmlEscape(const String& s) {
  String o; o.reserve(s.length());
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == '&') o += F("&amp;");
    else if (c == '<') o += F("&lt;");
    else if (c == '>') o += F("&gt;");
    else if (c == '"') o += F("&quot;");
    else o += c;
  }
  return o;
}

static void wsSendState() {
  unsigned long now = millis();
  if (!g_wsDirty && (now - g_lastWsStateMs) < 150) return;
  g_lastWsStateMs = now;
  g_wsDirty = false;

  bool staConnected = (g_staMode && WiFi.status() == WL_CONNECTED);
  int rssi = staConnected ? WiFi.RSSI() : 0;

  const char* shownColor = "off";
  bool shownBlink = false;
  const char* pattern = "solid";

  if (g_ledMode != LED_MODE_AUTO) {
    shownBlink = g_ledBlink;
    pattern = "manual";
    shownColor = (!g_ledBlink || g_ledBlinkPhase) ? ledModeName(g_ledMode) : "off";
  } else if (now < g_txPulseUntilMs) {
    shownColor = "blue";
    pattern = "tx";
  } else if (!staConnected || g_error != A51_ERR_OK) {
    shownColor = g_statusBlinkPhase ? "red" : "off";
    shownBlink = true;
    pattern = "error";
  } else {
    shownColor = "green";
  }

  StaticJsonDocument<384> doc;
  doc["type"] = "state";
  doc["mode"] = g_staMode ? "STA" : "AP";
  doc["ip"] = g_staMode ? WiFi.localIP().toString() : WiFi.softAPIP().toString();
  doc["wifi"] = staConnected ? "connected" : "disconnected";
  doc["rssi"] = rssi;
  doc["source"] = sourceName(g_lastSource);

  JsonObject err = doc.createNestedObject("error");
  err["code"] = (int)g_error;
  err["name"] = errorName(g_error);

  JsonObject ch1 = doc.createNestedObject("ch1");
  ch1["pct"] = (int)g_ch1Pct;
  ch1["pin"] = PWM1_PIN;

  JsonObject ch2 = doc.createNestedObject("ch2");
  ch2["pct"] = (int)g_ch2Pct;
  ch2["pin"] = PWM2_PIN;

  JsonObject led = doc.createNestedObject("led");
  led["mode"] = ledModeName(g_ledMode);
  led["color"] = shownColor;
  led["blink"] = shownBlink;
  led["pattern"] = pattern;
  led["manualBlink"] = g_ledBlink ? 1 : 0;
  led["manualBlinkMs"] = (int)g_ledBlinkMs;
  led["manualLevel"] = ledLevelName(g_ledLevel);
  led["activeHigh"] = LED_ACTIVE_HIGH ? 1 : 0;

  String out;
  serializeJson(doc, out);
  ws.textAll(out);
}

static void registerCommonStatic() {
  server.serveStatic("/", LittleFS, "/").setDefaultFile("index.html");
}

static void registerApi() {
  server.on("/api/state", HTTP_GET, [](AsyncWebServerRequest* request) {
    StaticJsonDocument<384> doc;
    bool staConnected = (g_staMode && WiFi.status() == WL_CONNECTED);

    doc["ok"] = true;
    doc["mode"] = g_staMode ? "STA" : "AP";
    doc["ip"] = g_staMode ? WiFi.localIP().toString() : WiFi.softAPIP().toString();
    doc["wifi"] = staConnected ? "connected" : "disconnected";
    doc["rssi"] = staConnected ? WiFi.RSSI() : 0;
    doc["source"] = sourceName(g_lastSource);

    JsonObject err = doc.createNestedObject("error");
    err["code"] = (int)g_error;
    err["name"] = errorName(g_error);

    JsonObject ch1 = doc.createNestedObject("ch1");
    ch1["pin"] = PWM1_PIN;
    ch1["pct"] = (int)g_ch1Pct;
    ch1["raw"] = (int)pctToRaw(g_ch1Pct);

    JsonObject ch2 = doc.createNestedObject("ch2");
    ch2["pin"] = PWM2_PIN;
    ch2["pct"] = (int)g_ch2Pct;
    ch2["raw"] = (int)pctToRaw(g_ch2Pct);

    JsonObject led = doc.createNestedObject("led");
    led["mode"] = ledModeName(g_ledMode);
    led["manualBlink"] = g_ledBlink ? 1 : 0;
    led["manualBlinkMs"] = (int)g_ledBlinkMs;
    led["manualLevel"] = ledLevelName(g_ledLevel);
    led["activeHigh"] = LED_ACTIVE_HIGH ? 1 : 0;

    String out;
    serializeJson(doc, out);
    request->send(200, "application/json", out);
  });

  server.on("/api/resetwifi", HTTP_POST, [](AsyncWebServerRequest* request) {
    request->send(200, "application/json", "{\"ok\":true,\"restarting\":true}");
    delay(200);
    clearCredentials();
    ESP.restart();
  });

  server.on("/api/wifiscan", HTTP_GET, [](AsyncWebServerRequest* request) {
    int n = WiFi.scanComplete();
    if (n == -2) WiFi.scanNetworks(true);

    AsyncResponseStream* response = request->beginResponseStream("application/json");
    response->print("{\"ok\":true,\"n\":");
    response->print(n < 0 ? 0 : n);
    response->print(",\"nets\":[");
    if (n > 0) {
      for (int i = 0; i < n; i++) {
        if (i) response->print(',');
        response->print("{\"ssid\":\"");
        response->print(htmlEscape(WiFi.SSID(i)));
        response->print("\",\"rssi\":");
        response->print(WiFi.RSSI(i));
        response->print(",\"open\":");
        response->print(WiFi.encryptionType(i) == ENC_TYPE_NONE ? "true" : "false");
        response->print('}');
      }
    }
    response->print("]}");
    request->send(response);
  });

  server.on("/api/wifisave", HTTP_POST, [](AsyncWebServerRequest* request) {}, nullptr,
    [](AsyncWebServerRequest* request, uint8_t* data, size_t len, size_t, size_t) {
      StaticJsonDocument<256> doc;
      auto err = deserializeJson(doc, data, len);
      if (err || !doc.containsKey("ssid")) {
        request->send(400, "application/json", "{\"ok\":false,\"error\":\"missing ssid\"}");
        return;
      }

      String ssid = (const char*)doc["ssid"];
      String pass = doc.containsKey("pass") ? String((const char*)doc["pass"]) : String("");
      ssid.trim();
      if (ssid.length() == 0) {
        request->send(400, "application/json", "{\"ok\":false,\"error\":\"empty ssid\"}");
        return;
      }

      saveCredentials(ssid, pass);
      request->send(200, "application/json", "{\"ok\":true,\"restarting\":true}");
      delay(300);
      ESP.restart();
    });
}

static void onWsEvent(AsyncWebSocket* s, AsyncWebSocketClient* client, AwsEventType type, void* arg, uint8_t* data, size_t len) {
  (void)s;
  (void)client;

  if (type == WS_EVT_CONNECT) {
    g_wsDirty = true;
    wsSendState();
    return;
  }
  if (type != WS_EVT_DATA) return;

  AwsFrameInfo* info = (AwsFrameInfo*)arg;
  if (!info->final || info->index != 0 || info->len != len || info->opcode != WS_TEXT) return;

  StaticJsonDocument<192> doc;
  if (deserializeJson(doc, data, len)) return;

  const char* cmd = doc["cmd"] | "";
  if (!cmd[0]) return;

  if (strcmp(cmd, "set") == 0) {
    int ch = doc["ch"] | 0;
    int pct = constrain((int)(doc["pct"] | 0), 0, 100);
    if (ch == 1 || ch == 2) setChPct((uint8_t)ch, (uint8_t)pct, SRC_WEB);
    wsSendState();
    return;
  }

  if (strcmp(cmd, "ledtest") == 0) {
    String mode = doc["mode"] | "auto";
    String level = doc["level"] | "high";
    bool blink = ((int)(doc["blink"] | 0) == 1);
    unsigned long blinkMs = (unsigned long)(doc["blinkMs"] | 450);
    setLedSandbox(ledModeFromString(mode), ledLevelFromString(level), blink, blinkMs);
    wsSendState();
    return;
  }

  if (strcmp(cmd, "ping") == 0) {
    client->text("{\"type\":\"pong\"}");
    return;
  }
}

static void startSetupAP() {
  WiFi.mode(WIFI_AP_STA);
  WiFi.scanNetworks(true);
  WiFi.softAP(AP_SSID, AP_PASS);

  IPAddress ip = WiFi.softAPIP();
  dnsServer.start(53, "*", ip);

  server.on("/", HTTP_GET, [](AsyncWebServerRequest* request) {
    request->redirect("/setup.html");
  });
  server.onNotFound([](AsyncWebServerRequest* request) {
    request->redirect("/setup.html");
  });

  g_staMode = false;
  setError(A51_ERR_NO_CREDS);
  g_wsDirty = true;
}

static bool connectSTA(const String& ssid, const String& pass) {
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid.c_str(), pass.c_str());

  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED) {
    delay(200);
    if (millis() - start > 15000UL) return false;
  }

  g_staMode = true;
  setError(A51_ERR_OK);
  g_wsDirty = true;
  return true;
}

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println();
  Serial.println("BOOT: CLEAN NO-POT");

  EEPROM.begin(EEPROM_SIZE);

  if (!LittleFS.begin()) {
    setError(A51_ERR_FS);
  }

  pinMode(LED_R_PIN, OUTPUT);
  pinMode(LED_G_PIN, OUTPUT);
  pinMode(LED_B_PIN, OUTPUT);
  rgbAllOff();

  pinMode(PWM1_PIN, OUTPUT);
  pinMode(PWM2_PIN, OUTPUT);
  analogWriteRange(PWM_RANGE);
  analogWriteFreq(PWM_FREQ_HZ);
  writePwmOutputs();

  registerCommonStatic();
  registerApi();
  ws.onEvent(onWsEvent);
  server.addHandler(&ws);

  String ssid, pass;
  bool haveCreds = loadCredentials(ssid, pass);

  if (!haveCreds) {
    startSetupAP();
    server.begin();
  } else if (connectSTA(ssid, pass)) {
    server.on("/", HTTP_GET, [](AsyncWebServerRequest* request) {
      request->redirect("/index.html");
    });
    server.begin();
    ArduinoOTA.setHostname("area51-esp8266");
    ArduinoOTA.begin();
  } else {
    startSetupAP();
    setError(A51_ERR_WIFI_TIMEOUT);
    server.begin();
  }

  g_wsDirty = true;
}

void loop() {
  updateLed();
  ws.cleanupClients();

  if (millis() - g_lastWsStateMs > 250) {
    g_wsDirty = true;
    wsSendState();
  }

  if (!g_staMode) {
    dnsServer.processNextRequest();
    delay(1);
    return;
  }

  ArduinoOTA.handle();
  delay(1);
}
