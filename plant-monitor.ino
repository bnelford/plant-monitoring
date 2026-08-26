#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>

const char* ssid = "YOUR_WIFI_SSID";
const char* password = "YOUR_WIFI_PASSWORD";
ESP8266WebServer server(80);



// Pin definitions
const int moisturePin = A0;                       // Analog pin for soil moisture sensor
const int relayPin = D1;                          // Digital pin for relay control
const int dryValue = 600;                         // Sensor value when soil is dry (in air)
const int wetValue = 300;                         // Sensor value when soil is wet (in water)
int moistureThreshold = 10;                 // Moisture percentage below which pump turns on
unsigned long wateringDuration = 1000;      // Water for 5 seconds
unsigned long pumpActivations = 0;                // Counter for pump activations
unsigned long pumpActiveSeconds = 0;              // Total seconds pump has been ON
String plantName = "default";                      // Default plant name

void setup() {
  Serial.begin(115200);                           // Start Serial Monitor at 115200 baud
  pinMode(relayPin, OUTPUT);                      // Set relay pin as output
  digitalWrite(relayPin, HIGH);                   // Relay OFF (HIGH = off for most relay modules)
  
  WiFi.begin(ssid, password);                     // Connect to Wi-Fi
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nConnected to WiFi. IP: ");
  Serial.println(WiFi.localIP());

  server.on("/metrics", handleMetrics);            // Define endpoints
  server.on("/admin", HTTP_GET, handleAdminGet);
  server.on("/admin", HTTP_POST, handleAdminPost);
  server.begin();
  Serial.println("Server started");
}

void loop() {
  server.handleClient();
  
  int moisture = readMoisture();                  // Read moisture sensor

  Serial.print("Soil Moisture: ");                // Print moisture level to Serial Monitor
  Serial.print(moisture);
  Serial.println("%");

  
  if (moisture < moistureThreshold) {             // Control the pump based on moisture level
    digitalWrite(relayPin, LOW);                  // Turn ON pump (LOW activates relay)
    pumpActivations ++;
    unsigned long startTime = millis();
    Serial.println("Pump ON, Activations: " + String(pumpActivations));
    delay(wateringDuration);                      // Water for specified duration
    digitalWrite(relayPin, HIGH);                 // Pump OFF
    unsigned long endTime = millis();
    unsigned long duration = (endTime - startTime) / 1000; // Convert to seconds
    pumpActiveSeconds += duration;                // Increment runtime counter
    Serial.println("Pump OFF, Total Active Seconds: " + String(pumpActiveSeconds));
  }

  delay(1000); // Check every 1 second
}

int readMoisture() {
  int sensorValue = analogRead(moisturePin);
  int moisturePercentage = map(sensorValue, dryValue, wetValue, 0, 100);
  return constrain(moisturePercentage, 0, 100);
}

void handleMetrics() {
  int moisture = readMoisture();

  String response = "# HELP soil_moisture_percentage Soil moisture level in percent\n";
  response += "# TYPE soil_moisture_percentage gauge\n";
  response += "soil_moisture_percentage " + String(moisture) + "\n";
  response += "# HELP pump_state Pump state (1 = ON, 0 = OFF)\n";
  response += "# TYPE pump_state gauge\n";
  response += "pump_state " + String(digitalRead(relayPin) == LOW ? 1 : 0) + "\n";
  response += "# HELP pump_activations_total Total number of pump activations\n";
  response += "# TYPE pump_activations_total counter\n";
  response += "pump_activations_total " + String(pumpActivations) + "\n";
  response += "# HELP pump_active_seconds_total Total seconds the pump has been active\n";
  response += "# TYPE pump_active_seconds_total counter\n";
  response += "pump_active_seconds_total " + String(pumpActiveSeconds) + "\n";

  server.send(200, "text/plain", response);
}

void handleAdminGet() {
  // Serve HTML webpage
  String html = "<!DOCTYPE html><html><head><title>Plant Monitor Admin</title>";
  html += "<style>body { font-family: Arial; margin: 20px; }";
  html += ".container { max-width: 600px; margin: auto; }";
  html += "h1 { text-align: center; }";
  html += "label { display: block; margin: 10px 0 5px; }";
  html += "input { width: 100%; padding: 8px; margin-bottom: 10px; }";
  html += "button { padding: 10px 20px; background: #4CAF50; color: white; border: none; cursor: pointer; }";
  html += "button:hover { background: #45a049; }";
  html += "</style></head><body>";
  html += "<div class='container'>";
  html += "<h1>Plant Monitor Admin</h1>";
  html += "<h3>Current Settings</h3>";
  html += "<p>Plant Name: " + String(plantName) + "</p>";
  html += "<p>Moisture Threshold: " + String(moistureThreshold) + "%</p>";
  html += "<p>Watering Duration: " + String(wateringDuration) + "ms</p>";
  html += "<h3>Update Settings</h3>";
  html += "<form action='/admin' method='POST'>";
  html += "<label for='plantName'>Plant Name (max 20 characters):</label>";
  html += "<input type='text' name='plantName' value='" + String(plantName) + "' maxlength='20'>";
  html += "<label for='moistureThreshold'>Moisture Threshold (0-100%):</label>";
  html += "<input type='number' name='moistureThreshold' value='" + String(moistureThreshold) + "' min='0' max='100'>";
  html += "<label for='wateringDuration'>Watering Duration (1000-30000ms):</label>";
  html += "<input type='number' name='wateringDuration' value='" + String(wateringDuration) + "' min='1000' max='30000'>";
  html += "<button type='submit'>Update</button>";
  html += "</form>";
  html += "<a href='/metrics'>Metrics</a></div></body></html>";

  server.send(200, "text/html", html);
}

void handleAdminPost() {
  String response = "";
  bool updated = false;

  // Parse POST arguments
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

  // Respond with HTML
  String html = "<!DOCTYPE html><html><head><title>Plant Monitor Admin</title>";
  html += "<style>body { font-family: Arial; margin: 20px; text-align: center; }";
  html += "a { color: #4CAF50; }</style></head><body>";
  if (!updated && response == "") {
    html += "<h3>No valid parameters provided</h3>";
    server.send(400, "text/html", html);
  } else {
    html += "<h3>Update Result</h3><p>" + response + "</p>";
    html += "<a href='/admin'>Back to Admin</a>";
    Serial.println("Admin update: " + response);
    server.send(200, "text/html", html);
  }
}
