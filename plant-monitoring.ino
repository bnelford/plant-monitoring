#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <ArduinoOTA.h>
#include <ESP8266mDNS.h>
#include <EEPROM.h>
#include <time.h>

// Wi-Fi credentials are provided by secrets.h (gitignored — keep real values out of the repo)
#include "secrets.h"

ESP8266WebServer server(80);

// Pin definitions
const int moisturePin = A0; // Analog pin for soil moisture sensor
const int relayPin = D0;    // Digital pin for relay control
const int ledRedPin = D5;    // On-board status LED: RED   (dry / needs water)
const int ledYellowPin = D6; // On-board status LED: YELLOW (moisture getting low)
const int ledGreenPin = D7;  // On-board status LED: GREEN  (well watered)

// EEPROM structure - only for configuration, not counters
struct Settings {
  int moistureThreshold;
  unsigned long wateringDuration;
  char plantName[21]; // 20 chars + null terminator
  char hostname[21]; // 20 chars + null terminator for custom hostname
  bool pumpEnabled;  // Pump control enabled state
  bool ledEnabled;   // On-board status LED enabled state
  int dryValue;      // Moisture ADC reading in dry air (calibration)
  int wetValue;      // Moisture ADC reading submerged in water (calibration)
  int targetTolerance;  // +/- band around green center
  int ledBandWidth;     // Width of green "good" band
  uint32_t lastFoodDate; // Unix timestamp of last plant food (0 = never)
  uint16_t foodInterval; // Days between feedings (0 = disabled)
};

// Configurable variables (saved to EEPROM)
int moistureThreshold = 10; // Moisture percentage below which pump turns on
unsigned long wateringDuration = 1000; // Water for 1 second
String plantName = "default"; // Default plant name
String hostname = ""; // Custom hostname (empty means use plantName)
bool pumpEnabled = false; // Pump control enabled by default
bool ledEnabled = true;   // On-board status LED enabled by default
int dryValue = 600;  // ADC reading when soil is dry (in air) — calibrated via EEPROM
int wetValue = 300;  // ADC reading when soil is wet (submerged) — calibrated via EEPROM
int targetTolerance = 10;  // +/- band around the green center that stays solid green
int ledBandWidth = 20;     // Moisture % offset that centers the green "good" band
unsigned long lastFoodDate = 0; // Unix timestamp of last plant food (0 = never)
uint16_t foodInterval = 0;      // Days between feedings (0 = disabled)

// Wi-Fi keep-alive
unsigned long lastWifiAttempt = 0;                  // Last time we tried to (re)connect
const unsigned long wifiReconnectInterval = 10000;  // Min ms between reconnect attempts

// Runtime counters (NOT saved to EEPROM - Prometheus handles persistence)
unsigned long pumpActivations = 0; // Counter for pump activations (since boot)
unsigned long pumpActiveSeconds = 0; // Total seconds pump has been ON (since boot)
unsigned long lastPumpTime = 0; // Track last pump activation for cooldown
const unsigned long pumpCooldown = 30000; // 30-second cooldown (ms)

// Non-blocking LED update timing
unsigned long lastLedUpdate = 0;
const unsigned long ledUpdateInterval = 200; // Update LEDs every 200ms for visible blinking

// Safety mechanism - pump timeout watchdog
const unsigned long pumpSafetyTimeout = 10000; // Maximum 10 seconds for any pump operation
bool pumpSafetyError = false; // Set to true if pump runs too long
String safetyErrorMessage = ""; // Details about the safety error

// Sensor wiring self-test: an open (disconnected) sensor reads ~1023 on the ADC and
// a short to ground reads ~0. Neither is reachable in normal soil, so either means the
// sensor wiring is broken. While sensorFault is true we suppress automatic watering
// (don't water based on a lie) and show the fault LED.
bool sensorFault = false;
int lastSensorRaw = 0; // most recent raw ADC reading (exposed for diagnostics)
String sensorFaultReason = ""; // human-readable fault reason
int rawHistory[5] = {0,0,0,0,0}; // last 5 raw readings for stability check
int rawHistoryIdx = 0;

// v5: forward declarations for the JSON API + mDNS discovery
void setupMDNS();
void apiRespond(int code, String body);
void handleApiOptions();
void handleRoot();
void handleApiStatus();
void handleApiConfigGet();
void handleApiConfigPost();
void handleApiAction();
String jsonArg(String body, String key);

void setup() {
  // CRITICAL: Set relay pin FIRST before anything else to prevent spurious activation
  pinMode(relayPin, OUTPUT);
  digitalWrite(relayPin, HIGH); // Relay OFF (HIGH = off for most relay modules)
  delay(100); // Let pin stabilize
  digitalWrite(relayPin, HIGH); // Double-ensure relay is OFF

  // Initialize status LEDs OFF (HIGH = off when wired GPIO -> resistor -> LED -> GND)
  pinMode(ledRedPin, OUTPUT);
  pinMode(ledYellowPin, OUTPUT);
  pinMode(ledGreenPin, OUTPUT);
  digitalWrite(ledRedPin, LOW);
  digitalWrite(ledYellowPin, LOW);
  digitalWrite(ledGreenPin, LOW);

  Serial.begin(115200); // Start Serial Monitor at 115200 baud
  delay(100);
  Serial.println("\n\n=== Plant Monitor v6.1 Starting ===");
  Serial.print("Relay Pin (D0/GPIO16): ");
  Serial.println(digitalRead(relayPin) == HIGH ? "OFF (HIGH)" : "ON (LOW) - WARNING!");
  Serial.print("Pump Enabled (default): ");
  Serial.println(pumpEnabled ? "true" : "false");
  Serial.print("Status LED Enabled (default): ");
  Serial.println(ledEnabled ? "true" : "false");

  // Initialize EEPROM
  EEPROM.begin(sizeof(Settings));
  loadSettings();

  // Force relay OFF after loading settings (in case anything changed)
  digitalWrite(relayPin, HIGH);
  Serial.print("After loadSettings() - Relay Pin: ");
  Serial.println(digitalRead(relayPin) == HIGH ? "OFF (HIGH)" : "ON (LOW) - WARNING!");
  // Connect to Wi-Fi
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
    // Ensure relay stays OFF during WiFi connection
    digitalWrite(relayPin, HIGH);
  }
  Serial.println("\nConnected to WiFi. IP: ");
  Serial.println(WiFi.localIP());

  // Configure NTP for timestamps
  configTime(0, 0, "pool.ntp.org", "time.nist.gov");

  // Force relay OFF after WiFi connection
  digitalWrite(relayPin, HIGH);
  Serial.print("After WiFi connect - Relay Pin: ");
  Serial.println(digitalRead(relayPin) == HIGH ? "OFF (HIGH)" : "ON (LOW) - WARNING!");
  // Setup OTA with dynamic hostname
  String otaHostname = (hostname.length() > 0 ? hostname : plantName) + "-" + WiFi.macAddress().substring(12);
  otaHostname.replace(":", ""); // Remove colons from MAC address
  otaHostname.replace(" ", "_"); // Replace spaces with underscores for valid hostname
  ArduinoOTA.setHostname(otaHostname.c_str());
  // ArduinoOTA.setPassword("your_ota_password"); // Uncomment to enable OTA authentication
  ArduinoOTA.onStart([]() {
    Serial.println("OTA Update Started");
    digitalWrite(relayPin, HIGH); // Ensure pump is off during update
    // Turn status LEDs off during update (they are refreshed in loop() afterwards)
    digitalWrite(ledRedPin, LOW);
    digitalWrite(ledYellowPin, LOW);
    digitalWrite(ledGreenPin, LOW);
  });
  ArduinoOTA.onEnd([]() {
    Serial.println("\nOTA Update Complete");
  });
  ArduinoOTA.onProgress([](unsigned int progress, unsigned int total) {
    Serial.printf("Progress: %u%%\r", (progress / (total / 100)));
  });
  ArduinoOTA.onError([](ota_error_t error) {
    Serial.printf("Error[%u]: ", error);
    if (error == OTA_AUTH_ERROR) Serial.println("Auth Failed");
    else if (error == OTA_BEGIN_ERROR) Serial.println("Begin Failed");
    else if (error == OTA_CONNECT_ERROR) Serial.println("Connect Failed");
    else if (error == OTA_RECEIVE_ERROR) Serial.println("Receive Failed");
    else if (error == OTA_END_ERROR) Serial.println("End Failed");
  });
  ArduinoOTA.begin();
  setupMDNS();
  Serial.println("OTA ready, hostname: " + otaHostname);

  // Force relay OFF before starting server
  digitalWrite(relayPin, HIGH);
  Serial.print("After OTA setup - Relay Pin: ");
  Serial.println(digitalRead(relayPin) == HIGH ? "OFF (HIGH)" : "ON (LOW) - WARNING!");

  // Define server endpoints (v5: API + metrics only; HTML admin is now a separate app)
  server.on("/", HTTP_GET, handleRoot);
  server.on("/metrics", handleMetrics);
  server.on("/api/status", HTTP_GET, handleApiStatus);
  server.on("/api/status", HTTP_OPTIONS, handleApiOptions);
  server.on("/api/config", HTTP_GET, handleApiConfigGet);
  server.on("/api/config", HTTP_POST, handleApiConfigPost);
  server.on("/api/config", HTTP_OPTIONS, handleApiOptions);
  server.on("/api/action", HTTP_POST, handleApiAction);
  server.on("/api/action", HTTP_OPTIONS, handleApiOptions);
  server.begin();
  Serial.println("Server started");

  // FINAL relay check before entering main loop
  digitalWrite(relayPin, HIGH);
  Serial.println("\n=== SETUP COMPLETE ===");
  Serial.print("FINAL Relay Pin State: ");
  Serial.println(digitalRead(relayPin) == HIGH ? "OFF (HIGH) - SAFE" : "ON (LOW) - DANGER!");
  Serial.print("Pump Control Enabled: ");
  Serial.println(pumpEnabled ? "YES" : "NO");
  Serial.print("Status LED Enabled: ");
  Serial.println(ledEnabled ? "YES" : "NO");
  Serial.println("======================\n");
}

void loop() {
  ArduinoOTA.handle(); // Handle OTA updates
  MDNS.update();       // Service mDNS advertisements for discovery
  server.handleClient();

  // Wi-Fi keep-alive: auto-reconnect if the link drops (keep pump OFF while offline)
  if (WiFi.status() != WL_CONNECTED) {
    unsigned long now = millis();
    if (now - lastWifiAttempt > wifiReconnectInterval) {
      Serial.println("WiFi disconnected - forcing relay OFF and reconnecting");
      digitalWrite(relayPin, HIGH); // Pump safe while offline
      WiFi.begin(ssid, password);
      lastWifiAttempt = now;
    }
  }

  unsigned long now = millis();

  // Update LEDs frequently (every 200ms) so 1 Hz / 2 Hz blink patterns are visible
  if (now - lastLedUpdate >= ledUpdateInterval) {
    lastLedUpdate = now;
    int moisture = readMoisture();
    updateStatusLEDs(moisture);
  }

  // Full sensor read + pump control + debug every ~1 second
  static unsigned long lastFullCycle = 0;
  if (now - lastFullCycle >= 1000) {
    lastFullCycle = now;

    int moisture = readMoisture(); // Read moisture sensor

    // Drive the on-board 3-LED status monitor from the current moisture reading
    updateStatusLEDs(moisture);

    // Detailed debug output
    Serial.print("Soil Moisture: "); // Print moisture level to Serial Monitor
    Serial.print(moisture);
    Serial.print("% | Threshold: ");
    Serial.print(moistureThreshold);
    Serial.print("% | Pump Control: ");
    Serial.print(pumpEnabled ? "ENABLED" : "DISABLED");
    Serial.print(" | LED: ");
    Serial.print(getLedState(moisture) == 1 ? "GREEN" :
                 getLedState(moisture) == 2 ? "YELLOW-SOLID(OVER)" :
                 getLedState(moisture) == 3 ? "RED-SOLID(OVER)" :
                 getLedState(moisture) == 4 ? "YELLOW-BLINK(UNDER)" :
                 getLedState(moisture) == 5 ? "RED-BLINK(UNDER)" :
                 getLedState(moisture) == 6 ? "FAULT" : "OFF");
    Serial.print(" | Relay Pin: ");
    Serial.println(digitalRead(relayPin) == HIGH ? "OFF (HIGH)" : "ON (LOW)");

    // Safety check: Force relay OFF if pump control is disabled or safety error
    if (!pumpEnabled || pumpSafetyError) {
      if (digitalRead(relayPin) == LOW) {
        digitalWrite(relayPin, HIGH);
        Serial.println("!!! WARNING: Relay was ON when pump disabled - forcing OFF !!!");
      }
    }

    // Control Pump (Automatic) with safety checks
    if (pumpEnabled && !pumpSafetyError && !sensorFault && moisture < moistureThreshold) {
      unsigned long currentTime = millis();
      if (currentTime - lastPumpTime >= pumpCooldown) {
        pumpActivations++;
        Serial.println("Pump ON (auto), Activations: " + String(pumpActivations));
        unsigned long startTime = millis();

        bool success = runPumpSafely(wateringDuration);

        if (success) {
          lastPumpTime = millis();
          unsigned long duration = (lastPumpTime - startTime) / 1000;
          pumpActiveSeconds += duration;
          Serial.println("Pump OFF (auto), Total Active Seconds: " + String(pumpActiveSeconds));
        } else {
          // Safety error occurred - pump is now disabled
          Serial.println("!!! AUTOMATIC PUMP OPERATION ABORTED - SAFETY ERROR !!!");
        }
      }
    }
  }
}

int readMoisture() {
  int sensorValue = analogRead(moisturePin);
  lastSensorRaw = sensorValue;
  rawHistory[rawHistoryIdx] = sensorValue;
  rawHistoryIdx = (rawHistoryIdx + 1) % 5;

  // Wiring self-test: open (≈1023) or short (≈0) are impossible in normal soil.
  if (sensorValue <= 5) {
    sensorFault = true;
    sensorFaultReason = "SHORT (raw=" + String(sensorValue) + " ≤ 5) — check wiring, possible short to GND";
  } else if (sensorValue >= 1018) {
    sensorFault = true;
    sensorFaultReason = "OPEN (raw=" + String(sensorValue) + " ≥ 1018) — sensor disconnected or broken wire";
  } else {
    sensorFault = false;
    sensorFaultReason = "";
  }

  int moisturePercentage = map(sensorValue, dryValue, wetValue, 0, 100); // dry=dryValue, wet=wetValue
  return constrain(moisturePercentage, 0, 100);
}

// Compute the on-board LED state code for the current moisture reading:
//   0 = off (disabled)
//   1 = green solid       (within target band — ideal)
//   2 = yellow solid      (mildly over-watered)
//   3 = red solid         (severely over-watered)
//   4 = yellow blinking   (mildly under-watered, 1 Hz)
//   5 = red blinking      (severely under-watered, 1 Hz; pump runs)
//   6 = fault             (yellow + red blinking at 2 Hz)
int getLedState(int moisture) {
  if (!ledEnabled) return 0;
  if (pumpSafetyError || sensorFault) return 6;
  int greenLo = moistureThreshold + targetTolerance;
  int greenHi  = moistureThreshold + ledBandWidth + targetTolerance;
  int overHi   = greenHi + targetTolerance;
  if (moisture >= greenLo && moisture <= greenHi) return 1;   // good -> solid green
  if (moisture > overHi)                return 3;            // severely over -> solid red
  if (moisture > greenHi)               return 2;            // mildly over   -> solid yellow
  if (moisture < moistureThreshold)     return 5;            // severely under -> blink red
  return 4;                                                  // mildly under  -> blink yellow
}

// Drive the status LEDs from the current moisture reading.
// Solid = no watering action needed; blinking = under-watered (action happening).
// Under-water blink is ~1 Hz; the pump-safety fault blinks yellow+red at ~2 Hz.
void updateStatusLEDs(int moisture) {
  int state = getLedState(moisture);
  bool blink1 = (millis() % 1000) < 500;   // 1 Hz
  bool blink2 = (millis() % 500) < 250;    // 2 Hz (fault)
  digitalWrite(ledRedPin, LOW);
  digitalWrite(ledYellowPin, LOW);
  digitalWrite(ledGreenPin, LOW);
  switch (state) {
    case 1: digitalWrite(ledGreenPin, HIGH); break;                 // solid green
    case 2: digitalWrite(ledYellowPin, HIGH); break;                // solid yellow (mild over)
    case 3: digitalWrite(ledRedPin, HIGH); break;                   // solid red (severe over)
    case 4: digitalWrite(ledYellowPin, blink1 ? HIGH : LOW); break; // blink yellow (mild under)
    case 5: digitalWrite(ledRedPin, blink1 ? HIGH : LOW); break;    // blink red (severe under)
    case 6:                                                            // fault: yellow + red @ 2 Hz
      digitalWrite(ledYellowPin, blink2 ? HIGH : LOW);
      digitalWrite(ledRedPin, blink2 ? HIGH : LOW);
      break;
    // case 0: all off (already cleared)
  }
}

// Safe pump operation with timeout protection
bool runPumpSafely(unsigned long duration) {
  if (pumpSafetyError) {
    Serial.println("SAFETY ERROR: Pump operation blocked due to previous timeout");
    return false;
  }

  if (duration > pumpSafetyTimeout) {
    Serial.println("SAFETY ERROR: Requested duration exceeds safety limit");
    pumpSafetyError = true;
    safetyErrorMessage = "Requested duration (" + String(duration) + "ms) exceeds 10s safety limit";
    return false;
  }

  digitalWrite(relayPin, LOW); // Pump ON
  unsigned long startTime = millis();
  unsigned long elapsed = 0;

  // Monitor pump runtime with safety timeout
  while (elapsed < duration) {
    if (elapsed > pumpSafetyTimeout) {
      // SAFETY TIMEOUT TRIGGERED
      digitalWrite(relayPin, HIGH); // EMERGENCY SHUTOFF
      pumpSafetyError = true;
      safetyErrorMessage = "EMERGENCY SHUTOFF: Pump ran for " + String(elapsed) + "ms (exceeded 10s limit). Check connections!";
      Serial.println("!!! " + safetyErrorMessage);
      return false;
    }

    // Allow other operations to continue
    ArduinoOTA.handle();
    server.handleClient();
    delay(100); // Check every 100ms
    elapsed = millis() - startTime;
  }

  digitalWrite(relayPin, HIGH); // Pump OFF normally
  return true;
}

void loadSettings() {
  Settings settings;
  EEPROM.get(0, settings);
  if (settings.moistureThreshold >= 0 && settings.moistureThreshold <= 100) {
    moistureThreshold = settings.moistureThreshold;
  }
  if (settings.wateringDuration >= 1000 && settings.wateringDuration <= 30000) {
    wateringDuration = settings.wateringDuration;
  }
  // Force a terminator before any C-string read. Uninitialized EEPROM is 0xFF
  // with no NUL, and strlen() would walk off the struct.
  settings.plantName[sizeof(settings.plantName) - 1] = '\0';
  settings.hostname[sizeof(settings.hostname) - 1] = '\0';
  if (eepromTextOk(settings.plantName)) {
    plantName = String(settings.plantName);
  }
  if (eepromTextOk(settings.hostname)) {
    hostname = String(settings.hostname);
  }
  // Load pumpEnabled from EEPROM (will be false by default if struct is uninitialized)
  // Uncomment the line below if you want to restore saved state:
  // pumpEnabled = settings.pumpEnabled;

  // ledEnabled: only trust it if it is a valid bool (existing v3.1 EEPROM has
  // no concept of this field, so default it ON for a fresh/upgraded device).
  if (settings.ledEnabled == 0 || settings.ledEnabled == 1) {
    ledEnabled = settings.ledEnabled;
  } else {
    ledEnabled = true;
  }

  // Sensor calibration (dry reading must be higher than wet reading)
  if (settings.dryValue > settings.wetValue &&
      settings.dryValue <= 1024 && settings.wetValue >= 0) {
    dryValue = settings.dryValue;
    wetValue = settings.wetValue;
  } else {
    dryValue = 600;
    wetValue = 300;
  }

  // LED band settings (defaults if uninitialized EEPROM)
  if (settings.targetTolerance >= 1 && settings.targetTolerance <= 50) {
    targetTolerance = settings.targetTolerance;
  } else {
    targetTolerance = 10;
  }
  if (settings.ledBandWidth >= 5 && settings.ledBandWidth <= 80) {
    ledBandWidth = settings.ledBandWidth;
  } else {
    ledBandWidth = 20;
  }

  lastFoodDate = settings.lastFoodDate;
  // Reset garbage EEPROM value (0xFFFFFFFF = uninitialized)
  if (lastFoodDate == 0xFFFFFFFF) lastFoodDate = 0;
  if (settings.foodInterval >= 0 && settings.foodInterval <= 365) {
    foodInterval = settings.foodInterval;
  } else {
    foodInterval = 0;
  }

  // Counters always start at 0 on boot - Prometheus tracks historical data
  pumpActivations = 0;
  pumpActiveSeconds = 0;

  Serial.println("Settings loaded from EEPROM");
  Serial.println("Pump Control: " + String(pumpEnabled ? "Enabled" : "Disabled"));
  Serial.println("Status LED: " + String(ledEnabled ? "Enabled" : "Disabled"));
}

void saveSettings() {
  Settings settings;
  settings.moistureThreshold = moistureThreshold;
  settings.wateringDuration = wateringDuration;
  strncpy(settings.plantName, plantName.c_str(), sizeof(settings.plantName) - 1);
  settings.plantName[sizeof(settings.plantName) - 1] = '\0'; // Ensure null termination
  strncpy(settings.hostname, hostname.c_str(), sizeof(settings.hostname) - 1);
  settings.hostname[sizeof(settings.hostname) - 1] = '\0'; // Ensure null termination
  settings.pumpEnabled = pumpEnabled; // Save pump enabled state
  settings.ledEnabled = ledEnabled;   // Save status LED enabled state
  settings.dryValue = dryValue;       // Save sensor calibration
  settings.wetValue = wetValue;
  settings.targetTolerance = targetTolerance;  // Save LED band settings
  settings.ledBandWidth = ledBandWidth;
  settings.lastFoodDate = lastFoodDate;        // Save plant food timestamp
  settings.foodInterval = foodInterval;        // Save feeding interval
  // Note: counters are NOT saved - Prometheus tracks them
  EEPROM.put(0, settings);
  EEPROM.commit();
  Serial.println("Settings saved to EEPROM");
}

void handleMetrics() {
  int moisture = readMoisture();
  String macSuffix = WiFi.macAddress().substring(12);
  macSuffix.replace(":", ""); // Remove colons
  String otaHostname = (hostname.length() > 0 ? hostname : plantName) + "-" + macSuffix;
  String response = "";
  // Metadata as comments (not scraped by Prometheus)
  response += "# Plant Name: " + metricsPlain(plantName) + "\n";
  response += "# IP Address: " + WiFi.localIP().toString() + "\n";
  response += "# OTA Hostname: " + otaHostname + "\n";
  response += "# HELP soil_moisture_percentage Soil moisture level in percent\n";
  response += "# TYPE soil_moisture_percentage gauge\n";
  response += "soil_moisture_percentage " + String(moisture) + "\n";
  response += "# HELP pump_state Pump state (1 = ON, 0 = OFF)\n";
  response += "# TYPE pump_state gauge\n";
  response += "pump_state " + String(digitalRead(relayPin) == LOW ? 1 : 0) + "\n";
  response += "# HELP current_threshold_percentage Soil moisture threshold in percent\n";
  response += "# TYPE current_threshold_percentage gauge\n";
  response += "current_threshold_percentage " + String(moistureThreshold) + "\n";
  response += "# HELP pump_activations_total Total number of pump activations (since boot - use Prometheus for historical totals)\n";
  response += "# TYPE pump_activations_total counter\n";
  response += "pump_activations_total " + String(pumpActivations) + "\n";
  response += "# HELP pump_active_seconds_total Total seconds the pump has been active (since boot - use Prometheus for historical totals)\n";
  response += "# TYPE pump_active_seconds_total counter\n";
  response += "pump_active_seconds_total " + String(pumpActiveSeconds) + "\n";
  response += "# HELP pump_enabled Pump enabled state (1 = enabled, 0 = disabled)\n";
  response += "# TYPE pump_enabled gauge\n";
  response += "pump_enabled " + String(pumpEnabled ? 1 : 0) + "\n"; // Expose pump enabled state
  response += "# HELP led_enabled On-board status LED enabled state (1 = enabled, 0 = disabled)\n";
  response += "# TYPE led_enabled gauge\n";
  response += "led_enabled " + String(ledEnabled ? 1 : 0) + "\n";
  response += "# HELP status_led On-board LED state (0=off,1=green solid,2=yellow solid/mild-over,3=red solid/severe-over,4=yellow blink/mild-under,5=red blink/severe-under,6=fault)\n";
  response += "# TYPE status_led gauge\n";
  response += "status_led " + String(getLedState(moisture)) + "\n";
  response += "# HELP sensor_raw Raw moisture sensor ADC reading (0-1023; ~0=short, ~1023=open)\n";
  response += "# TYPE sensor_raw gauge\n";
  response += "sensor_raw " + String(lastSensorRaw) + "\n";
  response += "# HELP sensor_fault Sensor wiring fault (1 = open/short detected, 0 = ok)\n";
  response += "# TYPE sensor_fault gauge\n";
  response += "sensor_fault " + String(sensorFault ? 1 : 0) + "\n";
  response += "# HELP wifi_connected WiFi connection state (1 = connected, 0 = disconnected)\n";
  response += "# TYPE wifi_connected gauge\n";
  response += "wifi_connected " + String(WiFi.status() == WL_CONNECTED ? 1 : 0) + "\n";
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.send(200, "text/plain", response);
}

// DEPRECATED in v5: the HTML admin UI now lives in a separate Docker app.
// These handlers are no longer routed and kept only for reference.
void handleAdminGet_DEPRECATED() {
  int moisture = readMoisture();
  int ledState = getLedState(moisture);
  String macSuffix = WiFi.macAddress().substring(12);
  macSuffix.replace(":", ""); // Remove colons
  String otaHostname = (hostname.length() > 0 ? hostname : plantName) + "-" + macSuffix;
  String html = "<!DOCTYPE html><html><head><meta charset='UTF-8'><meta name='viewport' content='width=device-width,initial-scale=1'>";
  html += "<title>" + String(plantName) + " Monitor</title>";
  html += "<style>*{margin:0;padding:0;box-sizing:border-box}";
  html += "body{font-family:-apple-system,BlinkMacSystemFont,Segoe UI,Roboto,sans-serif;background:linear-gradient(135deg,#667eea 0%,#764ba2 100%);min-height:100vh;padding:20px}";
  html += ".card{background:#fff;border-radius:16px;box-shadow:0 8px 32px rgba(0,0,0,.1);max-width:600px;margin:0 auto 20px;overflow:hidden}";
  html += ".header{background:linear-gradient(135deg,#667eea,#764ba2);color:#fff;padding:24px;text-align:center}";
  html += ".header h1{font-size:24px;font-weight:600;margin-bottom:4px}";
  html += ".header p{opacity:.9;font-size:14px}";
  html += ".section{padding:24px}";
  html += ".section-title{font-size:18px;font-weight:600;color:#333;margin-bottom:16px;display:flex;align-items:center}";
  html += ".status-grid{display:grid;gap:12px}";
  html += ".status-item{display:flex;justify-content:space-between;align-items:center;padding:12px;background:#f8f9fa;border-radius:8px;transition:.2s}";
  html += ".status-item:hover{background:#f1f3f5}";
  html += ".status-label{font-weight:500;color:#495057}";
  html += ".badge{padding:4px 12px;border-radius:12px;font-size:13px;font-weight:500}";
  html += ".ok{background:#d3f9d8;color:#2b8a3e}";
  html += ".warn{background:#ffe8cc;color:#e8590c}";
  html += ".error{background:#ffe0e0;color:#c92a2a}";
  html += ".led-dot{display:inline-block;width:14px;height:14px;border-radius:50%;margin-right:8px;vertical-align:middle}";
  html += ".led-dot.red{background:#fa5252;box-shadow:0 0 8px #fa5252}";
  html += ".led-dot.yellow{background:#ffd43b;box-shadow:0 0 8px #ffd43b}";
  html += ".led-dot.green{background:#51cf66;box-shadow:0 0 8px #51cf66}";
  html += "@keyframes ledblink{0%,49%{opacity:1}50%,100%{opacity:.15}}";
  html += ".led-dot.blink{animation:ledblink 1s steps(1,end) infinite}";
  html += ".led-dot.blink-fast{animation:ledblink .5s steps(1,end) infinite}";
  html += ".info-grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(140px,1fr));gap:12px;margin-bottom:20px}";
  html += ".info-item{background:#f8f9fa;padding:12px;border-radius:8px;text-align:center}";
  html += ".info-label{font-size:12px;color:#868e96;margin-bottom:4px}";
  html += ".info-value{font-size:16px;font-weight:600;color:#212529}";
  html += "label{display:block;font-size:14px;font-weight:500;color:#495057;margin:16px 0 8px}";
  html += "input{width:100%;padding:10px;border:2px solid #e9ecef;border-radius:8px;font-size:14px;transition:.2s}";
  html += "input:focus{outline:none;border-color:#667eea}";
  html += ".btn-group{display:grid;grid-template-columns:repeat(2,1fr);gap:12px;margin-top:20px}";
  html += "button{padding:12px;border:none;border-radius:8px;font-size:14px;font-weight:500;cursor:pointer;transition:.2s}";
  html += ".btn-primary{background:#667eea;color:#fff}.btn-primary:hover{background:#5568d3}";
  html += ".btn-danger{background:#fa5252;color:#fff}.btn-danger:hover{background:#e03131}";
  html += ".btn-info{background:#4dabf7;color:#fff}.btn-info:hover{background:#339af0}";
  html += ".btn-warning{background:#ff922b;color:#fff}.btn-warning:hover{background:#fd7e14}";
  html += ".footer{text-align:center;padding:16px;background:#f8f9fa;font-size:13px;color:#868e96}";
  html += ".footer a{color:#667eea;text-decoration:none}";
  html += ".alert{background:#ffe0e0;color:#c92a2a;padding:16px;margin:20px;border-left:4px solid #c92a2a;border-radius:8px}";
  html += ".alert strong{display:block;margin-bottom:8px;font-size:16px}</style></head><body>";
  html += "<div class='card'><div class='header'><h1>🌱 " + String(plantName) + "</h1><p>" + otaHostname + "</p></div>";

  // Safety Error Alert (if any)
  if (pumpSafetyError) {
    html += "<div class='alert'><strong>⚠️ SAFETY ERROR</strong>" + safetyErrorMessage + "<br><br><strong>PUMP DISABLED.</strong> Reboot device to clear error.</div>";
  }

  // System Status Section
  html += "<div class='section'><div class='section-title'>System Status</div><div class='status-grid'>";

  // WiFi Status
  html += "<div class='status-item'><span class='status-label'>WiFi</span>";
  html += "<span class='badge ok'>" + String(WiFi.RSSI()) + " dBm</span></div>";

  // Moisture Sensor Status
  int sensorRaw = lastSensorRaw;
  int currentMoisture = moisture;
  html += "<div class='status-item'><span class='status-label'>Moisture</span>";
  if (sensorFault) {
    if (sensorRaw >= 1018)
      html += "<span class='badge error'>" + String(currentMoisture) + "% (OPEN, raw=" + String(sensorRaw) + ")</span>";
    else
      html += "<span class='badge error'>" + String(currentMoisture) + "% (SHORT, raw=" + String(sensorRaw) + ")</span>";
  } else {
    html += "<span class='badge ok'>" + String(currentMoisture) + "% (raw " + String(sensorRaw) + ")</span>";
  }
  html += "</div>";

  // Relay/Pump Status
  html += "<div class='status-item'><span class='status-label'>Pump</span>";
  bool relayPhysicallyOn = digitalRead(relayPin) == LOW;
  if (pumpSafetyError) {
    html += "<span class='badge error'>SAFETY ERROR</span>";
  } else if (!pumpEnabled) {
    html += "<span class='badge error'>Disabled</span>";
  } else if (relayPhysicallyOn) {
    html += "<span class='badge warn'>Active</span>";
  } else {
    html += "<span class='badge ok'>Ready</span>";
  }
  html += "</div>";

  // On-board LED Status
  int greenLo = moistureThreshold + targetTolerance;
  int greenHi = moistureThreshold + ledBandWidth + targetTolerance;
  int overHi  = greenHi + targetTolerance;
  html += "<div class='status-item'><span class='status-label'>Status LED</span>";
  if (!ledEnabled) {
    html += "<span class='badge error'>Disabled</span>";
  } else if (ledState == 6) {
    html += "<span class='led-dot red blink-fast'></span><span class='led-dot yellow blink-fast'></span>";
    if (sensorFault && !pumpSafetyError)
      html += "<span class='badge error'>Sensor fault (check wiring/calibration)</span>";
    else if (pumpSafetyError && !sensorFault)
      html += "<span class='badge error'>Pump fault (safety timeout)</span>";
    else
      html += "<span class='badge error'>Fault (yellow+red blinking)</span>";
  } else if (ledState == 5) {
    html += "<span class='led-dot red blink'></span><span class='badge error'>Severely under (red blinking)</span>";
  } else if (ledState == 4) {
    html += "<span class='led-dot yellow blink'></span><span class='badge warn'>Mildly under (yellow blinking)</span>";
  } else if (ledState == 3) {
    html += "<span class='led-dot red'></span><span class='badge error'>Severely over (red solid)</span>";
  } else if (ledState == 2) {
    html += "<span class='led-dot yellow'></span><span class='badge warn'>Mildly over (yellow solid)</span>";
  } else {
    html += "<span class='led-dot green'></span><span class='badge ok'>Good (green solid)</span>";
  }
  html += "</div>";

  // LED threshold band (only when the indicator is active)
  if (ledEnabled) {
    html += "<div class='status-item'><span class='status-label'>LED Thresholds</span>";
    html += "<span class='badge warn'>Red blink &lt; " + String(moistureThreshold) + "% | Yellow blink " + String(moistureThreshold) + "–" + String(greenLo) + "% | Green " + String(greenLo) + "–" + String(greenHi) + "% | Yellow solid " + String(greenHi) + "–" + String(overHi) + "% | Red solid &gt; " + String(overHi) + "%</span></div>";
  }

  // Uptime
  unsigned long uptime = millis() / 1000;
  unsigned long days = uptime / 86400;
  unsigned long hours = (uptime % 86400) / 3600;
  unsigned long minutes = (uptime % 3600) / 60;
  html += "<div class='status-item'><span class='status-label'>Uptime</span>";
  html += "<span class='badge ok'>" + String(days) + "d " + String(hours) + "h " + String(minutes) + "m</span></div>";

  html += "</div></div>";

  // Sensor Diagnostics (wiring / calibration self-test)
  html += "<div class='section'><div class='section-title'>Sensor Diagnostics</div><div class='status-grid'>";
  html += "<div class='status-item'><span class='status-label'>Raw ADC</span><span class='badge ok'>" + String(lastSensorRaw) + " / 1023</span></div>";
  html += "<div class='status-item'><span class='status-label'>Calibration</span><span class='badge ok'>dry=" + String(dryValue) + " wet=" + String(wetValue) + "</span></div>";
  html += "<div class='status-item'><span class='status-label'>Wiring</span>";
  if (sensorFault) {
    if (lastSensorRaw >= 1018)
      html += "<span class='badge error'>OPEN (disconnected)</span>";
    else
      html += "<span class='badge error'>SHORT (to ground)</span>";
  } else if (lastSensorRaw < wetValue || lastSensorRaw > dryValue) {
    html += "<span class='badge warn'>Out of calibration — recalibrate</span>";
  } else {
    html += "<span class='badge ok'>OK</span>";
  }
  html += "</div></div>";

  // Device Info
  html += "<div class='section'><div class='section-title'>Device Info</div><div class='info-grid'>";
  html += "<div class='info-item'><div class='info-label'>IP Address</div><div class='info-value'>" + WiFi.localIP().toString() + "</div></div>";
  html += "<div class='info-item'><div class='info-label'>MAC Address</div><div class='info-value'>" + WiFi.macAddress() + "</div></div>";
  html += "<div class='info-item'><div class='info-label'>Threshold</div><div class='info-value'>" + String(moistureThreshold) + "%</div></div>";
  html += "<div class='info-item'><div class='info-label'>Duration</div><div class='info-value'>" + String(wateringDuration / 1000) + "s</div></div>";
  html += "<div class='info-item'><div class='info-label'>Dry (air)</div><div class='info-value'>" + String(dryValue) + "</div></div>";
  html += "<div class='info-item'><div class='info-label'>Wet (water)</div><div class='info-value'>" + String(wetValue) + "</div></div>";
  html += "</div></div>";

  // Settings Form
  html += "<div class='section'><div class='section-title'>Configuration</div>";
  html += "<form action='/admin' method='POST'>";
  html += "<label>Plant Name</label><input type='text' name='plantName' value='" + String(plantName) + "' maxlength='20'>";
  html += "<label>Hostname (optional)</label><input type='text' name='hostname' value='" + hostname + "' maxlength='20' pattern='[a-zA-Z0-9_-]*' placeholder='Leave empty to use plant name' title='Naming convention: letters, numbers, hyphens and underscores only (no spaces), max 20 characters. Used as the OTA hostname; if blank it falls back to the plant name. Final device name: host-MAC or plant-MAC.'>";
  html += "<label>Moisture Threshold (%)</label><input type='number' name='moistureThreshold' value='" + String(moistureThreshold) + "' min='0' max='100'>";
  html += "<label>Watering Duration (ms)</label><input type='number' name='wateringDuration' value='" + String(wateringDuration) + "' min='1000' max='30000'>";
  html += "<label>Sensor Calibration — Dry reading (in air)</label><input type='number' name='dryValue' value='" + String(dryValue) + "' min='0' max='1024'>";
  html += "<label>Sensor Calibration — Wet reading (in water)</label><input type='number' name='wetValue' value='" + String(wetValue) + "' min='0' max='1024'>";
  html += "<div class='btn-group'>";
  html += "<button class='btn-primary' type='submit' name='update'>Save Settings</button>";
  html += "<button class='btn-warning' type='submit' name='togglePumpEnable'>" + String(pumpEnabled ? "Disable Pump" : "Enable Pump") + "</button>";
  html += "<button class='btn-info' type='submit' name='toggleLedEnable'>" + String(ledEnabled ? "Disable LED" : "Enable LED") + "</button>";
  html += "<button class='btn-info' type='submit' name='triggerPump'>Trigger Pump</button>";
  html += "<button class='btn-danger' type='submit' name='resetCounter'>Reset Counters</button>";
  html += "<button class='btn-info' type='submit' name='testLeds'>Test LEDs</button>";
  html += "</div></form></div>";

  // Footer
  html += "<div class='footer'><a href='/metrics'>View Metrics</a> | Plant Monitor v6.1</div>";
  html += "</div></body></html>";
  server.send(200, "text/html", html);
}

void handleAdminPost_DEPRECATED() {
  String response = "";
  bool updated = false;

  // Handle Update (plantName, hostname, moistureThreshold, wateringDuration)
  if (server.hasArg("update")) {
    if (server.hasArg("plantName")) {
      String newName = server.arg("plantName");
      if (newName.length() > 0 && newName.length() <= 20) {
        plantName = newName;
        response += "Updated plantName to " + String(plantName) + "<br>";
        updated = true;
      } else {
        response += "Invalid plantName (must be 1-20 characters)<br>";
      }
    }
    if (server.hasArg("hostname")) {
      String newHostname = server.arg("hostname");
      // Validate hostname: 0-20 characters, alphanumeric and underscores only (empty allowed)
      if (newHostname.length() <= 20 && newHostname.indexOf(" ") == -1) {
        bool valid = newHostname.length() == 0; // Empty hostname is valid (falls back to plantName)
        if (newHostname.length() > 0) {
          valid = true;
          for (char c : newHostname) {
            if (!isAlphaNumeric(c) && c != '_' && c != '-') {
              valid = false;
              break;
            }
          }
        }
        if (valid) {
          hostname = newHostname;
          response += "Updated hostname to " + (hostname.length() > 0 ? hostname : "Using Plant Name (" + plantName + ")") + "<br>";
          updated = true;
        } else {
          response += "Invalid hostname (use alphanumeric and underscores only)<br>";
        }
      } else {
        response += "Invalid hostname (must be 0-20 characters, no spaces)<br>";
      }
    }

    if (server.hasArg("moistureThreshold")) {
      int newThreshold = server.arg("moistureThreshold").toInt();
      if (newThreshold >= 0 && newThreshold <= 100) {
        moistureThreshold = newThreshold;
        response += "Updated moistureThreshold to " + String(moistureThreshold) + "%<br>";
        updated = true;
      } else {
        response += "Invalid moistureThreshold (must be 0-100)<br>";
      }
    }

    if (server.hasArg("wateringDuration")) {
      unsigned long newDuration = server.arg("wateringDuration").toInt();
      if (newDuration >= 1000 && newDuration <= 30000) {
        wateringDuration = newDuration;
        response += "Updated wateringDuration to " + String(wateringDuration) + "ms<br>";
        updated = true;
      } else {
        response += "Invalid wateringDuration (must be 1000-30000 ms)<br>";
      }
    }

    // Sensor calibration: dry must be greater than wet, both within ADC range
    if (server.hasArg("dryValue") || server.hasArg("wetValue")) {
      int nd = server.hasArg("dryValue") ? server.arg("dryValue").toInt() : dryValue;
      int nw = server.hasArg("wetValue") ? server.arg("wetValue").toInt() : wetValue;
      if (nd > nw && nd <= 1024 && nw >= 0) {
        dryValue = nd;
        wetValue = nw;
        response += "Updated calibration to dry=" + String(dryValue) + " wet=" + String(wetValue) + "<br>";
        updated = true;
      } else {
        response += "Invalid calibration (dry must be > wet, both 0-1024)<br>";
      }
    }

    if (updated) {
      saveSettings(); // Save updated settings to EEPROM
      // Update OTA hostname dynamically
      String macSuffix = WiFi.macAddress().substring(12);
      macSuffix.replace(":", ""); // Remove colons
      String otaHostname = (hostname.length() > 0 ? hostname : plantName) + "-" + macSuffix;
      otaHostname.replace(" ", "_"); // Replace spaces with underscores
      ArduinoOTA.setHostname(otaHostname.c_str());
      ArduinoOTA.begin(); // Reinitialize OTA with new hostname
      Serial.println("Admin update: " + response);
    }
  }

  // Handle Reset Counter (resets in-memory counters only)
  if (server.hasArg("resetCounter")) {
    pumpActivations = 0;
    pumpActiveSeconds = 0;
    // No EEPROM write needed - counters are runtime only
    response += "Reset pump counters to zero (session only)<br>";
    updated = true;
    Serial.println("Admin action: Reset pump counters (session only)");
  }

  // Handle Trigger Pump with safety checks
  if (server.hasArg("triggerPump")) {
    if (pumpSafetyError) {
      response += "SAFETY ERROR: Pump disabled due to timeout. Reboot device to clear error.<br>";
    } else if (!pumpEnabled) {
      response += "Pump is disabled. Enable it to trigger manually.<br>";
    } else {
      unsigned long currentTime = millis();
      if (currentTime - lastPumpTime >= pumpCooldown) {
        pumpActivations++;
        unsigned long startTime = millis();
        Serial.println("Manual Pump ON, Activations: " + String(pumpActivations));

        bool success = runPumpSafely(wateringDuration);

        if (success) {
          lastPumpTime = millis();
          unsigned long duration = (lastPumpTime - startTime) / 1000;
          pumpActiveSeconds += duration;
          response += "Successfully triggered pump for " + String(wateringDuration) + "ms<br>";
          updated = true;
          Serial.println("Admin action: Manual Pump OFF, Total Active Seconds: " + String(pumpActiveSeconds));
        } else {
          response += "SAFETY ERROR: " + safetyErrorMessage + "<br>";
          updated = true;
        }
      } else {
        response += "Pump on cooldown, try again in " + String((pumpCooldown - (currentTime - lastPumpTime)) / 1000) + " seconds<br>";
      }
    }
  }

  // Handle Toggle Pump Enable
  if (server.hasArg("togglePumpEnable")) {
    pumpEnabled = !pumpEnabled; // Toggle the state
    digitalWrite(relayPin, HIGH); // Ensure pump is OFF when toggling
    saveSettings(); // Save updated state
    response += "Pump control " + String(pumpEnabled ? "enabled" : "disabled") + "<br>";
    updated = true;
    Serial.println("Admin action: Pump control " + String(pumpEnabled ? "enabled" : "disabled"));
  }

  // Handle Toggle Status LED Enable
  if (server.hasArg("toggleLedEnable")) {
    ledEnabled = !ledEnabled; // Toggle the state
    if (!ledEnabled) {
      digitalWrite(ledRedPin, LOW);
      digitalWrite(ledYellowPin, LOW);
      digitalWrite(ledGreenPin, LOW);
    }
    saveSettings(); // Save updated state
    response += "Status LED " + String(ledEnabled ? "enabled" : "disabled") + "<br>";
    updated = true;
    Serial.println("Admin action: Status LED " + String(ledEnabled ? "enabled" : "disabled"));
  }

  // Handle LED wiring self-test: briefly cycle Red -> Yellow -> Green
  if (server.hasArg("testLeds")) {
    int seq[] = {ledRedPin, ledYellowPin, ledGreenPin};
    for (int i = 0; i < 3; i++) {
      digitalWrite(ledRedPin, LOW);
      digitalWrite(ledYellowPin, LOW);
      digitalWrite(ledGreenPin, LOW);
      digitalWrite(seq[i], HIGH);
      delay(600);
    }
    digitalWrite(ledRedPin, LOW);
    digitalWrite(ledYellowPin, LOW);
    digitalWrite(ledGreenPin, LOW);
    response += "LED test complete (cycled Red, Yellow, Green)<br>";
    updated = true;
    Serial.println("Admin action: LED self-test");
  }

  // Respond with styled HTML
  String html = "<!DOCTYPE html><html><head><meta charset='UTF-8'><meta name='viewport' content='width=device-width,initial-scale=1'>";
  html += "<title>Action Result</title>";
  html += "<style>*{margin:0;padding:0;box-sizing:border-box}body{font-family:-apple-system,BlinkMacSystemFont,Segoe UI,Roboto,sans-serif;background:linear-gradient(135deg,#667eea 0%,#764ba2 100%);min-height:100vh;display:flex;align-items:center;justify-content:center;padding:20px}";
  html += ".card{background:#fff;border-radius:16px;box-shadow:0 8px 32px rgba(0,0,0,.1);max-width:500px;padding:32px;text-align:center}";
  html += "h2{color:#333;margin-bottom:16px}";
  html += ".msg{background:#f8f9fa;padding:16px;border-radius:8px;margin:20px 0;color:#495057;line-height:1.6}";
  html += "a{display:inline-block;margin-top:20px;padding:12px 24px;background:#667eea;color:#fff;text-decoration:none;border-radius:8px;font-weight:500}";
  html += "a:hover{background:#5568d3}</style></head><body><div class='card'>";
  if (!updated && response == "") {
    html += "<h2>⚠️ No Action</h2><div class='msg'>No valid parameters provided</div>";
  } else {
    html += "<h2>✓ Success</h2><div class='msg'>" + response + "</div>";
  }
  html += "<a href='/admin'>← Back to Admin</a></div></body></html>";
  server.send(updated ? 200 : 400, "text/html", html);
}

// ============================================================================
// v5 JSON API (controllers expose only API + metrics; CORS-enabled so the
// standalone admin UI can call each device directly from the browser).
// ============================================================================

// Minimal CORS-aware JSON sender + preflight handler.
void apiRespond(int code, String body) {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Access-Control-Allow-Methods", "GET, POST, OPTIONS");
  server.sendHeader("Access-Control-Allow-Headers", "Content-Type");
  server.send(code, "application/json", body);
}

void handleApiOptions() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Access-Control-Allow-Methods", "GET, POST, OPTIONS");
  server.sendHeader("Access-Control-Allow-Headers", "Content-Type");
  server.send(204, "text/plain", "");
}

// EEPROM text is accepted only when it is NUL-terminated inside the field and
// contains no control bytes or 0xFF (blank flash). UTF-8 above 0x7F is kept.
bool eepromTextOk(const char *s) {
  if (s == nullptr || s[0] == '\0') return false;
  for (const char *p = s; *p; p++) {
    unsigned char c = (unsigned char)*p;
    if (c < 0x20 || c == 0x7f || c == 0xff) return false;
  }
  return true;
}

bool hasControlChar(const String &in) {
  for (unsigned int i = 0; i < in.length(); i++) {
    unsigned char c = (unsigned char)in.charAt(i);
    if (c < 0x20 || c == 0x7f) return true;
  }
  return false;
}

// Escape a value for a JSON string. Names are echoed into every API response.
String jsonEscape(const String &in) {
  String out;
  out.reserve(in.length() + 4);
  for (unsigned int i = 0; i < in.length(); i++) {
    unsigned char c = (unsigned char)in.charAt(i);
    switch (c) {
      case '\"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\b': out += "\\b"; break;
      case '\f': out += "\\f"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (c < 0x20) {
          const char *hex = "0123456789abcdef";
          out += "\\u00";
          out += hex[c >> 4];
          out += hex[c & 0x0f];
        } else {
          out += (char)c;
        }
    }
  }
  return out;
}

// Prometheus comments are not samples, but a raw newline would start one.
String metricsPlain(const String &in) {
  String out;
  out.reserve(in.length());
  for (unsigned int i = 0; i < in.length(); i++) {
    unsigned char c = (unsigned char)in.charAt(i);
    if (c < 0x20 || c == 0x7f) out += ' ';
    else out += (char)c;
  }
  return out;
}

// True only when `key` is present as a JSON object key, not merely as text
// inside some other value (which used to clear hostname).
bool jsonHasKey(const String &body, const String &key) {
  String pat = "\"" + key + "\"";
  int from = 0;
  while (from < (int)body.length()) {
    int i = body.indexOf(pat, from);
    if (i < 0) return false;
    int j = i + pat.length();
    while (j < (int)body.length() && (body[j] == ' ' || body[j] == '\t' || body[j] == '\r' || body[j] == '\n')) j++;
    if (j < (int)body.length() && body[j] == ':') return true;
    from = i + pat.length();
  }
  return false;
}

// Extract a value for `key` from a flat JSON object (strings or numbers, no nesting).
String jsonArg(String body, String key) {
  int i = body.indexOf("\"" + key + "\"");
  if (i < 0) return "";
  int c = body.indexOf(":", i);
  if (c < 0) return "";
  int s = c + 1;
  while (s < body.length() && (body[s] == ' ' || body[s] == '\t')) s++;
  if (body[s] == '"') {
    int e = body.indexOf("\"", s + 1);
    if (e < 0) return "";
    return body.substring(s + 1, e);
  }
  int e = s;
  while (e < body.length() && body[e] != ',' && body[e] != '}' && body[e] != '\n' && body[e] != '\r') e++;
  return body.substring(s, e);
}

void handleRoot() {
  String json = "{\"name\":\"" + jsonEscape(plantName) + "\",\"version\":\"6.1\",\"mdns\":\"_plantmon._tcp.local\",\"endpoints\":[\"/metrics\",\"/api/status\",\"/api/config\",\"/api/action\"]}";
  apiRespond(200, json);
}

void handleApiStatus() {
  int moisture = readMoisture();
  int ledState = getLedState(moisture);
  String json = "{";
  json += "\"plantName\":\"" + jsonEscape(plantName) + "\",";
  json += "\"hostname\":\"" + jsonEscape(hostname.length() > 0 ? hostname : plantName) + "\",";
  json += "\"mac\":\"" + WiFi.macAddress() + "\",";
  json += "\"ip\":\"" + WiFi.localIP().toString() + "\",";
  json += "\"version\":\"6.1\",";
  json += "\"moisture\":" + String(moisture) + ",";
  json += "\"raw\":" + String(lastSensorRaw) + ",";
  json += "\"sensorFault\":" + String(sensorFault ? 1 : 0) + ",";
  json += "\"sensorFaultReason\":\"" + sensorFaultReason + "\",";

  // Raw history min/max for stability check
  int rawMin = rawHistory[0], rawMax = rawHistory[0], rawSum = 0, rawCount = 0;
  for (int i = 0; i < 5; i++) {
    if (rawHistory[i] == 0 && i > 0) continue; // skip unfilled slots
    if (rawHistory[i] < rawMin) rawMin = rawHistory[i];
    if (rawHistory[i] > rawMax) rawMax = rawHistory[i];
    rawSum += rawHistory[i];
    rawCount++;
  }
  json += "\"rawMin\":" + String(rawMin) + ",";
  json += "\"rawMax\":" + String(rawMax) + ",";
  json += "\"rawSpread\":" + String(rawMax - rawMin) + ",";
  json += "\"threshold\":" + String(moistureThreshold) + ",";
  json += "\"targetTolerance\":" + String(targetTolerance) + ",";
  json += "\"ledBandWidth\":" + String(ledBandWidth) + ",";
  json += "\"greenLo\":" + String(moistureThreshold + targetTolerance) + ",";
  json += "\"greenHi\":" + String(moistureThreshold + ledBandWidth + targetTolerance) + ",";
  json += "\"ledState\":" + String(ledState) + ",";
  json += "\"ledEnabled\":" + String(ledEnabled ? 1 : 0) + ",";
  json += "\"pumpEnabled\":" + String(pumpEnabled ? 1 : 0) + ",";
  json += "\"pumpState\":" + String(digitalRead(relayPin) == LOW ? 1 : 0) + ",";
  json += "\"pumpSafetyError\":" + String(pumpSafetyError ? 1 : 0) + ",";
  json += "\"wifiConnected\":" + String(WiFi.status() == WL_CONNECTED ? 1 : 0) + ",";
  json += "\"wifiRssi\":" + String(WiFi.RSSI()) + ",";
  json += "\"uptime\":" + String(millis() / 1000) + ",";
  json += "\"wateringDuration\":" + String(wateringDuration) + ",";
  json += "\"dryValue\":" + String(dryValue) + ",";
  json += "\"wetValue\":" + String(wetValue) + ",";
  json += "\"pumpActivations\":" + String(pumpActivations) + ",";
  json += "\"pumpActiveSeconds\":" + String(pumpActiveSeconds) + ",";
  json += "\"lastFoodDate\":" + String(lastFoodDate) + ",";
  json += "\"foodInterval\":" + String(foodInterval);
  json += "}";
  apiRespond(200, json);
}

void handleApiConfigGet() {
  String json = "{";
  json += "\"plantName\":\"" + jsonEscape(plantName) + "\",";
  json += "\"hostname\":\"" + jsonEscape(hostname) + "\",";
  json += "\"moistureThreshold\":" + String(moistureThreshold) + ",";
  json += "\"wateringDuration\":" + String(wateringDuration) + ",";
  json += "\"dryValue\":" + String(dryValue) + ",";
  json += "\"wetValue\":" + String(wetValue) + ",";
  json += "\"targetTolerance\":" + String(targetTolerance) + ",";
  json += "\"ledBandWidth\":" + String(ledBandWidth) + ",";
  json += "\"pumpEnabled\":" + String(pumpEnabled ? 1 : 0) + ",";
  json += "\"ledEnabled\":" + String(ledEnabled ? 1 : 0) + ",";
  json += "\"lastFoodDate\":" + String(lastFoodDate) + ",";
  json += "\"foodInterval\":" + String(foodInterval);
  json += "}";
  apiRespond(200, json);
}

void handleApiConfigPost() {
  String body = server.arg("plain");
  bool updated = false;
  String msg = "";

  String plant = jsonArg(body, "plantName");
  if (plant.length() > 0) {
    if (plant.length() <= 20 && !hasControlChar(plant)) { plantName = plant; updated = true; }
    else msg += "Invalid plantName; ";
  }
  if (jsonHasKey(body, "hostname")) {
    String hn = jsonArg(body, "hostname");
    if (hn.length() <= 20 && hn.indexOf(" ") < 0) {
      bool valid = (hn.length() == 0);
      for (unsigned int i = 0; i < hn.length(); i++) {
        char c = hn.charAt(i);
        if (isAlphaNumeric(c) || c == '_' || c == '-') valid = true; else { valid = false; break; }
      }
      if (valid) { hostname = hn; updated = true; }
      else msg += "Invalid hostname; ";
    } else msg += "Invalid hostname; ";
  }
  String th = jsonArg(body, "moistureThreshold");
  if (th.length() > 0) {
    int v = th.toInt();
    if (v >= 0 && v <= 100) { moistureThreshold = v; updated = true; }
    else msg += "Invalid threshold; ";
  }
  String wd = jsonArg(body, "wateringDuration");
  if (wd.length() > 0) {
    unsigned long v = wd.toInt();
    if (v >= 1000 && v <= 30000) { wateringDuration = v; updated = true; }
    else msg += "Invalid duration; ";
  }
  String dv = jsonArg(body, "dryValue");
  String wv = jsonArg(body, "wetValue");
  if (dv.length() > 0 || wv.length() > 0) {
    int nd = dv.length() > 0 ? dv.toInt() : dryValue;
    int nw = wv.length() > 0 ? wv.toInt() : wetValue;
    if (nd > nw && nd <= 1024 && nw >= 0) { dryValue = nd; wetValue = nw; updated = true; }
    else msg += "Invalid calibration; ";
  }
  String tt = jsonArg(body, "targetTolerance");
  if (tt.length() > 0) {
    int v = tt.toInt();
    if (v >= 1 && v <= 50) { targetTolerance = v; updated = true; }
    else msg += "Invalid targetTolerance; ";
  }
  String bw = jsonArg(body, "ledBandWidth");
  if (bw.length() > 0) {
    int v = bw.toInt();
    if (v >= 5 && v <= 80) { ledBandWidth = v; updated = true; }
    else msg += "Invalid ledBandWidth; ";
  }
  String lf = jsonArg(body, "lastFoodDate");
  if (lf.length() > 0) {
    unsigned long v = lf.toInt();
    lastFoodDate = v; updated = true;
  }
  String fi = jsonArg(body, "foodInterval");
  if (fi.length() > 0) {
    int v = fi.toInt();
    if (v >= 0 && v <= 365) { foodInterval = v; updated = true; }
    else msg += "Invalid foodInterval; ";
  }

  if (updated) {
    saveSettings();
    String macSuffix = WiFi.macAddress().substring(12);
    macSuffix.replace(":", "");
    String otaHostname = (hostname.length() > 0 ? hostname : plantName) + "-" + macSuffix;
    otaHostname.replace(" ", "_");
    ArduinoOTA.setHostname(otaHostname.c_str());
    ArduinoOTA.begin();
    setupMDNS();
  }
  if (msg.length() == 0) msg = "ok";
  apiRespond(updated ? 200 : 400,
             "{\"updated\":" + String(updated ? 1 : 0) + ",\"message\":\"" + jsonEscape(msg) + "\"}");
}

void handleApiAction() {
  String body = server.arg("plain");
  String action = jsonArg(body, "action");
  String msg = "";
  int code = 200;

  if (action == "triggerPump") {
    if (pumpSafetyError) { msg = "SAFETY ERROR"; code = 400; }
    else if (!pumpEnabled) { msg = "Pump disabled"; code = 400; }
    else {
      unsigned long currentTime = millis();
      if (currentTime - lastPumpTime >= pumpCooldown) {
        pumpActivations++;
        unsigned long startTime = millis();
        bool success = runPumpSafely(wateringDuration);
        if (success) {
          lastPumpTime = millis();
          pumpActiveSeconds += (lastPumpTime - startTime) / 1000;
          msg = "Pump triggered";
        } else { msg = "SAFETY ERROR: " + safetyErrorMessage; code = 500; }
      } else { msg = "Pump on cooldown"; code = 400; }
    }
  } else if (action == "togglePumpEnable") {
    pumpEnabled = !pumpEnabled;
    digitalWrite(relayPin, HIGH);
    saveSettings();
    msg = "Pump " + String(pumpEnabled ? "enabled" : "disabled");
  } else if (action == "toggleLedEnable") {
    ledEnabled = !ledEnabled;
    if (!ledEnabled) {
      digitalWrite(ledRedPin, LOW);
      digitalWrite(ledYellowPin, LOW);
      digitalWrite(ledGreenPin, LOW);
    }
    saveSettings();
    msg = "LED " + String(ledEnabled ? "enabled" : "disabled");
  } else if (action == "testLeds") {
    int seq[] = {ledRedPin, ledYellowPin, ledGreenPin};
    for (int i = 0; i < 3; i++) {
      digitalWrite(ledRedPin, LOW);
      digitalWrite(ledYellowPin, LOW);
      digitalWrite(ledGreenPin, LOW);
      digitalWrite(seq[i], HIGH);
      delay(600);
    }
    digitalWrite(ledRedPin, LOW);
    digitalWrite(ledYellowPin, LOW);
    digitalWrite(ledGreenPin, LOW);
    msg = "LED test complete";
  } else if (action == "markFood") {
    lastFoodDate = time(NULL);
    saveSettings();
    msg = "Plant food recorded";
  } else {
    msg = "Unknown action";
    code = 400;
  }
  apiRespond(code, "{\"action\":\"" + jsonEscape(action) + "\",\"message\":\"" + jsonEscape(msg) + "\"}");
}

// Advertise a DNS-SD service so the admin UI can discover all controllers on the LAN.
void setupMDNS() {
  String base = (hostname.length() > 0 ? hostname : plantName);
  base.replace(" ", "_");
  if (MDNS.begin(base.c_str())) {
    MDNS.addService("plantmon", "tcp", 80);
    MDNS.addServiceTxt("plantmon", "tcp", "name", plantName.c_str());
    MDNS.addServiceTxt("plantmon", "tcp", "mac", WiFi.macAddress().c_str());
    MDNS.addServiceTxt("plantmon", "tcp", "version", "6.1");
    Serial.println("mDNS service advertised: " + base);
  } else {
    Serial.println("mDNS begin failed");
  }
}
