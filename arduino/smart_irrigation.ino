/*
 * ============================================
 *   SMART IRRIGATION SYSTEM - ESP32 38-Pin
 * ============================================
 * Hardware:
 *   - ESP32 38-pin board
 *   - DHT11 (Temperature & Humidity) → GPIO 4
 *   - Soil Moisture Sensor (Analog)  → GPIO 34
 *   - DS18B20 Soil Temp Sensor       → GPIO 5  (optional)
 *   - Water Pump (via Relay)         → GPIO 26
 *   - LCD 16x2 I2C                   → SDA=GPIO 21, SCL=GPIO 22
 *
 * Libraries needed (install via Arduino Library Manager):
 *   - DHT sensor library (Adafruit)
 *   - Adafruit Unified Sensor
 *   - LiquidCrystal_I2C
 *   - ArduinoJson
 *   - WiFi (built-in ESP32)
 *   - HTTPClient (built-in ESP32)
 */

#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <DHT.h>
#include <LiquidCrystal_I2C.h>
#include <Wire.h>

// ─── WiFi Credentials ───────────────────────────────────────────
const char* WIFI_SSID     = "YOUR_WIFI_SSID";
const char* WIFI_PASSWORD = "YOUR_WIFI_PASSWORD";

// ─── Backend Server ─────────────────────────────────────────────
const char* SERVER_URL    = "http://YOUR_SERVER_IP:8000";  // Change to your server IP

// ─── Pin Definitions ────────────────────────────────────────────
#define DHT_PIN         4       // DHT11 data pin
#define DHT_TYPE        DHT11
#define SOIL_SENSOR_PIN 34      // Analog soil moisture pin (ADC1)
#define PUMP_RELAY_PIN  26      // Relay IN pin (active LOW)

// ─── Soil Moisture Calibration ──────────────────────────────────
// Calibrate these values for your sensor:
// Read sensor in dry air → DRY_VALUE
// Read sensor submerged in water → WET_VALUE
#define SOIL_DRY_VALUE  4095    // Raw ADC value when completely dry
#define SOIL_WET_VALUE  1200    // Raw ADC value when saturated

// ─── Thresholds ─────────────────────────────────────────────────
#define SOIL_MOISTURE_THRESHOLD  30   // % - Start pump below this
#define SOIL_MOISTURE_STOP       70   // % - Stop pump above this
#define MAX_PUMP_RUNTIME_MS      30000 // 30 sec max pump run safety limit

// ─── Timing ─────────────────────────────────────────────────────
#define SENSOR_READ_INTERVAL_MS  5000   // Read sensors every 5s
#define SERVER_SEND_INTERVAL_MS  10000  // Send to server every 10s
#define LCD_REFRESH_INTERVAL_MS  2000   // Refresh LCD every 2s

// ─── Objects ────────────────────────────────────────────────────
DHT dht(DHT_PIN, DHT_TYPE);
LiquidCrystal_I2C lcd(0x27, 16, 2);  // I2C addr 0x27, 16 cols, 2 rows

// ─── State Variables ────────────────────────────────────────────
float temperature    = 0.0;
float humidity       = 0.0;
int   soilMoisture   = 0;     // 0–100%
bool  pumpActive     = false;
bool  autoMode       = true;  // auto watering mode
unsigned long pumpStartTime = 0;

unsigned long lastSensorRead = 0;
unsigned long lastServerSend = 0;
unsigned long lastLCDRefresh = 0;
int           lcdPage        = 0;  // cycle LCD display pages

// ─────────────────────────────────────────────────────────────────
void setup() {
  Serial.begin(115200);
  Serial.println("\n🌱 Smart Irrigation System Starting...");

  // Pin modes
  pinMode(PUMP_RELAY_PIN, OUTPUT);
  digitalWrite(PUMP_RELAY_PIN, HIGH);  // HIGH = pump OFF (active-low relay)

  // Init DHT
  dht.begin();

  // Init LCD
  Wire.begin(21, 22);  // SDA, SCL
  lcd.init();
  lcd.backlight();
  lcd.setCursor(0, 0); lcd.print("Smart Irrigation");
  lcd.setCursor(0, 1); lcd.print("  Initializing..");
  delay(2000);

  // Connect WiFi
  connectWiFi();

  lcd.clear();
  lcd.setCursor(0, 0); lcd.print("System Ready!");
  delay(1500);
  lcd.clear();
}

// ─────────────────────────────────────────────────────────────────
void loop() {
  unsigned long now = millis();

  // 1. Read Sensors
  if (now - lastSensorRead >= SENSOR_READ_INTERVAL_MS) {
    lastSensorRead = now;
    readSensors();
    pumpControl();
  }

  // 2. Send data to server
  if (now - lastServerSend >= SERVER_SEND_INTERVAL_MS) {
    lastServerSend = now;
    sendDataToServer();
    fetchCommandFromServer();  // check for manual override commands
  }

  // 3. Refresh LCD
  if (now - lastLCDRefresh >= LCD_REFRESH_INTERVAL_MS) {
    lastLCDRefresh = now;
    updateLCD();
    lcdPage = (lcdPage + 1) % 3;  // cycle through 3 pages
  }

  // 4. Safety: max pump runtime
  if (pumpActive && (now - pumpStartTime >= MAX_PUMP_RUNTIME_MS)) {
    Serial.println("⚠️  Safety: Max pump runtime reached. Stopping pump.");
    setPump(false);
  }
}

// ─────────────────────────────────────────────────────────────────
void readSensors() {
  // DHT11
  float h = dht.readHumidity();
  float t = dht.readTemperature();

  if (!isnan(h) && !isnan(t)) {
    humidity    = h;
    temperature = t;
  } else {
    Serial.println("⚠️  DHT11 read failed");
  }

  // Soil Moisture (analog, inverted: higher ADC = drier)
  int rawSoil = analogRead(SOIL_SENSOR_PIN);
  soilMoisture = map(rawSoil, SOIL_DRY_VALUE, SOIL_WET_VALUE, 0, 100);
  soilMoisture = constrain(soilMoisture, 0, 100);

  Serial.printf("📊 Temp: %.1f°C | Humidity: %.1f%% | Soil: %d%%\n",
                temperature, humidity, soilMoisture);
}

// ─────────────────────────────────────────────────────────────────
void pumpControl() {
  if (!autoMode) return;  // skip if manual mode

  if (!pumpActive && soilMoisture < SOIL_MOISTURE_THRESHOLD) {
    Serial.println("💧 Soil dry → Starting pump");
    setPump(true);
  } else if (pumpActive && soilMoisture >= SOIL_MOISTURE_STOP) {
    Serial.println("✅ Soil wet enough → Stopping pump");
    setPump(false);
  }
}

// ─────────────────────────────────────────────────────────────────
void setPump(bool state) {
  pumpActive = state;
  // Active-LOW relay: LOW = ON, HIGH = OFF
  digitalWrite(PUMP_RELAY_PIN, state ? LOW : HIGH);

  if (state) {
    pumpStartTime = millis();
    Serial.println("🔵 Pump ON");
  } else {
    Serial.println("🔴 Pump OFF");
  }
}

// ─────────────────────────────────────────────────────────────────
void updateLCD() {
  lcd.clear();

  switch (lcdPage) {
    case 0:  // Page 1: Temp & Humidity
      lcd.setCursor(0, 0);
      lcd.printf("Temp: %.1fC", temperature);
      lcd.setCursor(0, 1);
      lcd.printf("Hum:  %.1f%%", humidity);
      break;

    case 1:  // Page 2: Soil moisture
      lcd.setCursor(0, 0);
      lcd.print("Soil Moisture:");
      lcd.setCursor(0, 1);
      lcd.printf("%d%%  ", soilMoisture);
      // Visual bar
      int bars = map(soilMoisture, 0, 100, 0, 8);
      for (int i = 0; i < bars; i++) lcd.print(char(255));
      break;

    case 2:  // Page 3: Pump status
      lcd.setCursor(0, 0);
      lcd.print("Pump: ");
      lcd.print(pumpActive ? "RUNNING  " : "IDLE     ");
      lcd.setCursor(0, 1);
      lcd.print(autoMode ? "Mode: AUTO  " : "Mode: MANUAL");
      break;
  }
}

// ─────────────────────────────────────────────────────────────────
void sendDataToServer() {
  if (WiFi.status() != WL_CONNECTED) {
    reconnectWiFi();
    return;
  }

  HTTPClient http;
  String url = String(SERVER_URL) + "/api/sensor-data";
  http.begin(url);
  http.addHeader("Content-Type", "application/json");

  // Build JSON payload
  StaticJsonDocument<256> doc;
  doc["temperature"]   = temperature;
  doc["humidity"]      = humidity;
  doc["soil_moisture"] = soilMoisture;
  doc["pump_active"]   = pumpActive;
  doc["auto_mode"]     = autoMode;
  doc["device_id"]     = "ESP32_001";

  String payload;
  serializeJson(doc, payload);

  int statusCode = http.POST(payload);
  if (statusCode == 200) {
    Serial.println("✅ Data sent to server");
  } else {
    Serial.printf("❌ Server error: %d\n", statusCode);
  }
  http.end();
}

// ─────────────────────────────────────────────────────────────────
void fetchCommandFromServer() {
  if (WiFi.status() != WL_CONNECTED) return;

  HTTPClient http;
  String url = String(SERVER_URL) + "/api/command/ESP32_001";
  http.begin(url);

  int statusCode = http.GET();
  if (statusCode == 200) {
    String response = http.getString();
    StaticJsonDocument<128> doc;
    DeserializationError err = deserializeJson(doc, response);

    if (!err) {
      const char* cmd = doc["command"];
      if (cmd) {
        if (strcmp(cmd, "PUMP_ON") == 0) {
          autoMode = false;
          setPump(true);
          Serial.println("📡 Remote command: PUMP_ON");
        } else if (strcmp(cmd, "PUMP_OFF") == 0) {
          autoMode = false;
          setPump(false);
          Serial.println("📡 Remote command: PUMP_OFF");
        } else if (strcmp(cmd, "AUTO_MODE") == 0) {
          autoMode = true;
          Serial.println("📡 Remote command: AUTO_MODE");
        }
      }
    }
  }
  http.end();
}

// ─────────────────────────────────────────────────────────────────
void connectWiFi() {
  lcd.clear();
  lcd.setCursor(0, 0); lcd.print("Connecting WiFi");
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  Serial.print("📶 Connecting to WiFi");

  int attempts = 0;
  while (WiFi.status() != WL_CONNECTED && attempts < 30) {
    delay(500);
    Serial.print(".");
    lcd.setCursor(attempts % 16, 1); lcd.print(".");
    attempts++;
  }

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\n✅ WiFi Connected: " + WiFi.localIP().toString());
    lcd.clear();
    lcd.setCursor(0, 0); lcd.print("WiFi Connected!");
    lcd.setCursor(0, 1); lcd.print(WiFi.localIP().toString());
    delay(2000);
  } else {
    Serial.println("\n❌ WiFi Failed - running offline");
    lcd.clear();
    lcd.setCursor(0, 0); lcd.print("WiFi FAILED");
    lcd.setCursor(0, 1); lcd.print("Offline Mode");
    delay(2000);
  }
}

void reconnectWiFi() {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("📶 Reconnecting WiFi...");
    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    delay(3000);
  }
}
