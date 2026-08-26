#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <ArduinoOTA.h>
#include <EEPROM.h>

// Wi-Fi credentials
const char* ssid = "YOUR_WIFI_SSID"; // Replace with your Wi-Fi SSID
const char* password = "YOUR_WIFI_PASSWORD"; // Replace with your Wi-Fi password
ESP8266WebServer server(80);

// Pin definitions
const int moisturePin = A0;                       // Analog pin for soil moisture sensor
const int relayPin = D1;                          // Digital pin for relay control
const int dryValue = 600;                         // Sensor value when soil is dry (in air)
const int wetValue = 300;                         // Sensor value when soil is wet (in water)

// EEPROM structure
struct Settings {
  int moistureThreshold;
  unsigned long wateringDuration;
  char plantName[21]; // 20 chars + null terminator
  char hostname[21];  // 20 chars + null terminator for custom hostname
  unsigned long pumpActivations;
  unsigned long pumpActiveSeconds;
};

// Configurable variables
int moistureThreshold = 10;                       // Moisture percentage below which pump turns on
unsigned long wateringDuration = 1000;            // Water for 1 second
String plantName = "default";                     // Default plant name
String hostname = "";                             // Custom hostname (empty means use plantName)
unsigned long pumpActivations = 0;                // Counter for pump activations
unsigned long pumpActiveSeconds = 0;              // Total seconds pump has been ON
unsigned long lastPumpTime = 0;                   // Track last pump activation for cooldown
const unsigned long pumpCooldown = 30000;         // 30-second cooldown (ms)

void setup() {
  Serial.begin(115200);                           // Start Serial Monitor at 115200 baud
  pinMode(relayPin, OUTPUT);                      // Set relay pin as output
  digitalWrite(relayPin, HIGH);                   // Relay OFF (HIGH = off for most relay modules)
  
  // Initialize EEPROM
  EEPROM.begin(sizeof(Settings));
  loadSettings();

  // Connect to Wi-Fi
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nConnected to WiFi. IP: ");
  Serial.println(WiFi.localIP());

  // Setup OTA with dynamic hostname
  String otaHostname = (hostname.length() > 0 ? hostname : plantName) + "-" + WiFi.macAddress().substring(12);
  otaHostname.replace(":", ""); // Remove colons from MAC address
  otaHostname.replace(" ", "_"); // Replace spaces with underscores for valid hostname
  ArduinoOTA.setHostname(otaHostname.c_str());
  // ArduinoOTA.setPassword("your_ota_password"); // Uncomment to enable OTA authentication
  ArduinoOTA.onStart([]() {
    Serial.println("OTA Update Started");
    digitalWrite(relayPin, HIGH); // Ensure pump is off during update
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
  Serial.println("OTA ready, hostname: " + otaHostname);

  // Define server endpoints
  server.on("/metrics", handleMetrics);
  server.on("/admin", HTTP_GET, handleAdminGet);
  server.on("/admin", HTTP_POST, handleAdminPost);
  server.begin();
  Serial.println("Server started");
}

void loop() {
  ArduinoOTA.handle(); // Handle OTA updates
  server.handleClient();
  
  int moisture = readMoisture();                  // Read moisture sensor

  Serial.print("Soil Moisture: ");                // Print moisture level to Serial Monitor
  Serial.print(moisture);
  Serial.println("%");

  // Control Pump (Automatic)
  if (moisture < moistureThreshold) {
    unsigned long currentTime = millis();
    if (currentTime - lastPumpTime >= pumpCooldown) {
      digitalWrite(relayPin, LOW);                // Turn ON pump (LOW activates relay)
      pumpActivations++;
      unsigned long startTime = millis();
      Serial.println("Pump ON, Activations: " + String(pumpActivations));
      delay(wateringDuration);                    // Water for specified duration
      digitalWrite(relayPin, HIGH);               // Pump OFF
      lastPumpTime = millis();
      unsigned long duration = (lastPumpTime - startTime) / 1000;
      pumpActiveSeconds += duration;              // Increment runtime counter
      Serial.println("Pump OFF, Total Active Seconds: " + String(pumpActiveSeconds));
      saveSettings();                            // Save updated counters
    }
  }

  delay(1000); // Check every 1 second
}

int readMoisture() {
  int sensorValue = analogRead(moisturePin);
  int moisturePercentage = map(sensorValue, dryValue, wetValue, 0, 100);
  return constrain(moisturePercentage, 0, 100);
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
  if (strlen(settings.plantName) > 0 && strlen(settings.plantName) <= 20) {
    plantName = String(settings.plantName);
  }
  if (strlen(settings.hostname) > 0 && strlen(settings.hostname) <= 20) {
    hostname = String(settings.hostname);
  }
  pumpActivations = settings.pumpActivations;
  pumpActiveSeconds = settings.pumpActiveSeconds;
  Serial.println("Settings loaded from EEPROM");
}

void saveSettings() {
  Settings settings;
  settings.moistureThreshold = moistureThreshold;
  settings.wateringDuration = wateringDuration;
  strncpy(settings.plantName, plantName.c_str(), sizeof(settings.plantName) - 1);
  settings.plantName[sizeof(settings.plantName) - 1] = '\0'; // Ensure null termination
  strncpy(settings.hostname, hostname.c_str(), sizeof(settings.hostname) - 1);
  settings.hostname[sizeof(settings.hostname) - 1] = '\0'; // Ensure null termination
  settings.pumpActivations = pumpActivations;
  settings.pumpActiveSeconds = pumpActiveSeconds;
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
  response += "# Plant Name: " + plantName + "\n";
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
  response += "# HELP pump_activations_total Total number of pump activations\n";
  response += "# TYPE pump_activations_total counter\n";
  response += "pump_activations_total " + String(pumpActivations) + "\n";
  response += "# HELP pump_active_seconds_total Total seconds the pump has been active\n";
  response += "# TYPE pump_active_seconds_total counter\n";
  response += "pump_active_seconds_total " + String(pumpActiveSeconds) + "\n";

  server.send(200, "text/plain", response);
}

void handleAdminGet() {
  String macSuffix = WiFi.macAddress().substring(12);
  macSuffix.replace(":", ""); // Remove colons
  String otaHostname = (hostname.length() > 0 ? hostname : plantName) + "-" + macSuffix;

  String html = "<!DOCTYPE html><html><head><title>" + String(plantName) + " Monitor Admin</title>";
  html += "<style>body { font-family: Arial; margin: 20px; }";
  html += ".container { max-width: 600px; margin: auto; }";
  html += "h1 { text-align: center; }";
  html += "label { display: block; margin: 10px 0 5px; }";
  html += "input { width: 100%; padding: 8px; margin-bottom: 10px; }";
  html += "button { padding: 10px 20px; background: #4CAF50; color: white; border: none; cursor: pointer; }";
  html += "button:hover { background: #45a049; }";
  html += "button[name='resetCounter'] { background: #f44336; }";
  html += "button[name='resetCounter']:hover { background: #d32f2f; }";
  html += "button[name='triggerPump'] { background: #2196F3; }";
  html += "button[name='triggerPump']:hover { background: #1976D2; }";
  html += "</style></head><body>";
  html += "<div class='container'>";
  html += "<h1>" + String(plantName) + " Monitor Admin</h1>";
  html += "<h3>Current Settings</h3>";
  html += "<p>Plant Name: " + String(plantName) + "</p>";
  html += "<p>Hostname: " + (hostname.length() > 0 ? hostname : "Using Plant Name (" + plantName + ")") + "</p>";
  html += "<p>OTA Hostname: " + otaHostname + "</p>";
  html += "<p>IP Address: " + WiFi.localIP().toString() + "</p>";
  html += "<p>Moisture Threshold: " + String(moistureThreshold) + "%</p>";
  html += "<p>Watering Duration: " + String(wateringDuration) + "ms</p>";
  html += "<h3>Update Settings</h3>";
  html += "<form action='/admin' method='POST'>";
  html += "<label for='plantName'>Update Plant Name (max 20 characters):</label>";
  html += "<input type='text' name='plantName' value='" + String(plantName) + "' maxlength='20'>";
  html += "<label for='hostname'>Update Hostname (max 20 characters, alphanumeric and underscores, optional):</label>";
  html += "<input type='text' name='hostname' value='" + hostname + "' maxlength='20' pattern='[a-zA-Z0-9_]*'>";
  html += "<label for='moistureThreshold'>Moisture Threshold (0-100%):</label>";
  html += "<input type='number' name='moistureThreshold' value='" + String(moistureThreshold) + "' min='0' max='100'>";
  html += "<label for='wateringDuration'>Watering Duration (1000-30000ms):</label>";
  html += "<input type='number' name='wateringDuration' value='" + String(wateringDuration) + "' min='1000' max='30000'>";
  html += "<button type='submit' name='update'>Update</button>";
  html += "<button type='submit' name='resetCounter'>Reset Counter</button>";
  html += "<button type='submit' name='triggerPump'>Trigger Pump</button>";
  html += "</form>";
  html += "<a href='/metrics'>Metrics</a></div></body></html>";

  server.send(200, "text/html", html);
}

void handleAdminPost() {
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
            if (!isAlphaNumeric(c) && c != '_') {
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
  
  // Handle Reset Counter
  if (server.hasArg("resetCounter")) {
    pumpActivations = 0;
    pumpActiveSeconds = 0;
    saveSettings(); // Save reset counters to EEPROM
    response += "Reset pump counters to zero<br>";
    updated = true;
    Serial.println("Admin action: Reset pump counters");
  }
  
  // Handle Trigger Pump
  if (server.hasArg("triggerPump")) {
    unsigned long currentTime = millis();
    if (currentTime - lastPumpTime >= pumpCooldown) {
      digitalWrite(relayPin, LOW); // Pump ON
      pumpActivations++;
      unsigned long startTime = millis();
      Serial.println("Manual Pump ON, Activations: " + String(pumpActivations));
      
      delay(wateringDuration);
      
      digitalWrite(relayPin, HIGH); // Pump OFF
      lastPumpTime = millis();
      unsigned long duration = (lastPumpTime - startTime) / 1000;
      pumpActiveSeconds += duration;
      saveSettings(); // Save updated counters
      response += "Manually triggered pump for " + String(wateringDuration) + "ms<br>";
      updated = true;
      Serial.println("Admin action: Manual Pump OFF, Total Active Seconds: " + String(pumpActiveSeconds));
    } else {
      response += "Pump on cooldown, try again in " + String((pumpCooldown - (currentTime - lastPumpTime)) / 1000) + " seconds<br>";
    }
  }
  
  // Respond with HTML
  String html = "<!DOCTYPE html><html><head><title>Plant Monitor Admin</title>";
  html += "<style>body { font-family: Arial; margin: 20px; text-align: center; }";
  html += "a { color: #4CAF50; }</style></head><body>";
  if (!updated && response == "") {
    html += "<h3>No valid parameters provided</h3>";
  } else {
    html += "<h3>Action Result</h3><p>" + response + "</p>";
  }
  html += "<a href='/admin'>Back to Admin</a>";
  server.send(updated ? 200 : 400, "text/html", html);
}
