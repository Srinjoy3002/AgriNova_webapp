#include <ESP8266WiFi.h>
#include <Firebase_ESP_Client.h>

// ==== CONFIGURATION ====
#define WIFI_SSID "Srinjoy5G"
#define WIFI_PASSWORD "gotohell"
#define API_KEY "AIzaSyCII_qpWN7Xj0-qEYtIIQNzDmDoObywHoI"
#define DATABASE_URL "https://ledblink-f184b-default-rtdb.asia-southeast1.firebasedatabase.app/"
#define USER_EMAIL "srinjoyt06@gmail.com"
#define USER_PASSWORD "00112233"

// Pin defs
#define PUMP1_IN1 4        // D2 (GPIO4)
#define PUMP1_IN2 5        // D1 (GPIO5)
#define PUMP2_IN1 12       // D6 (GPIO12)
#define PUMP2_IN2 13       // D7 (GPIO13)
#define TRIG_PIN 14        // D5 (GPIO14)
#define ECHO_PIN 15        // D8 (GPIO15)
#define SOIL_MOISTURE_PIN A0
#define BUTTON_PIN 0       // GPIO0 (D3)

const int SOIL_DRY_RAW = 1023;
const int SOIL_WET_RAW = 400;

FirebaseData fbdo;
FirebaseAuth auth;
FirebaseConfig config;

unsigned long prevMillis = 0;
bool lastButtonState = HIGH;

float tankMinCm = 2.0;
float newTankMaxCm = 30.0;

void pump1On() {
  digitalWrite(PUMP1_IN1, HIGH);
  digitalWrite(PUMP1_IN2, LOW);
}
void pump1Off() {
  digitalWrite(PUMP1_IN1, LOW);
  digitalWrite(PUMP1_IN2, LOW);
}
void pump2On() {
  digitalWrite(PUMP2_IN1, HIGH);
  digitalWrite(PUMP2_IN2, LOW);
}
void pump2Off() {
  digitalWrite(PUMP2_IN1, LOW);
  digitalWrite(PUMP2_IN2, LOW);
}

int readSoilMoisturePercent() {
  int raw = analogRead(SOIL_MOISTURE_PIN);
  if (raw > SOIL_DRY_RAW) raw = SOIL_DRY_RAW;
  if (raw < SOIL_WET_RAW) raw = SOIL_WET_RAW;
  float percent = ((float)(SOIL_DRY_RAW - raw) / (SOIL_DRY_RAW - SOIL_WET_RAW)) * 100.0;
  return (int)percent;
}

long readDistanceCM() {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);
  long duration = pulseIn(ECHO_PIN, HIGH, 30000);
  if (duration == 0) return -1;
  return (duration * 0.0343) / 2;
}

int calcTankPercent(long distCm) {
  if (distCm < 0) return 0;
  if (distCm <= tankMinCm) return 100;
  if (distCm >= newTankMaxCm) return 0;
  float tankDepth = newTankMaxCm - tankMinCm;
  return 100 - (int)(((distCm - tankMinCm) * 100.0) / tankDepth);
}

void checkButtonPress() {
  bool buttonState = digitalRead(BUTTON_PIN);
  if (lastButtonState == HIGH && buttonState == LOW) {
    long dist = readDistanceCM();
    if (dist > 0) {
      newTankMaxCm = dist;
      Serial.printf("Button pressed. New tank empty height set to %.1f cm\n", newTankMaxCm);
      if (Firebase.RTDB.setInt(&fbdo, "/sensors/tankHeight", (int)newTankMaxCm)) {
        Serial.println("Calibration updated on Firebase.");
      } else {
        Serial.printf("Firebase write failed: %s\n", fbdo.errorReason().c_str());
      }
    } else {
      Serial.println("Invalid distance for calibration.");
    }
  }
  lastButtonState = buttonState;
}

void setup() {
  pinMode(PUMP1_IN1, OUTPUT);
  pinMode(PUMP1_IN2, OUTPUT);
  pinMode(PUMP2_IN1, OUTPUT);
  pinMode(PUMP2_IN2, OUTPUT);

  pump1Off();
  pump2Off();

  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  pinMode(BUTTON_PIN, INPUT_PULLUP);

  Serial.begin(115200);

  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  Serial.print("Connecting to Wi-Fi");
  while (WiFi.status() != WL_CONNECTED) {
    Serial.print(".");
    delay(300);
  }
  Serial.println();
  Serial.printf("Connected with IP: %s\n", WiFi.localIP().toString().c_str());

  config.api_key = API_KEY;
  auth.user.email = USER_EMAIL;
  auth.user.password = USER_PASSWORD;
  config.database_url = DATABASE_URL;
  Firebase.reconnectNetwork(true);
  fbdo.setBSSLBufferSize(4096, 1024);
  fbdo.setResponseSize(2048);
  Firebase.begin(&config, &auth);
  Firebase.setDoubleDigits(2);
  config.timeout.serverResponse = 10000;
}

void loop() {
  checkButtonPress();

  if (Firebase.ready() && (millis() - prevMillis > 2000 || prevMillis == 0)) {
    prevMillis = millis();

    long dist = readDistanceCM();
    int tankPercent = calcTankPercent(dist);
    int soilMoisturePct = readSoilMoisturePercent();

    Serial.printf("Distance: %ld cm, Tank: %d%%, Soil Moisture: %d%%\n", dist, tankPercent, soilMoisturePct);

    // Manual pump1 control from Firebase only
    int pump1State = 0;
    if (Firebase.RTDB.getInt(&fbdo, "/controls/pump1")) {
      pump1State = fbdo.intData();
      if (tankPercent > 80 && pump1State) {
        pump1Off();
        Serial.println("Pump1 forcibly turned OFF (tank > 80%)");
        Firebase.RTDB.setBool(&fbdo, "/controls/pump1", false);
      } else if (pump1State) {
        pump1On();
      } else {
        pump1Off();
      }
    } else {
      pump1Off();
    }

    // Manual pump2 control from Firebase only
    int pump2State = 0;
    if (Firebase.RTDB.getInt(&fbdo, "/controls/pump2")) {
      pump2State = fbdo.intData();
      if (soilMoisturePct > 30 && pump2State) {
        pump2Off();
        Serial.println("Pump2 forcibly turned OFF (moisture > 30%)");
        Firebase.RTDB.setBool(&fbdo, "/controls/pump2", false);
      } else if (pump2State) {
        pump2On();
      } else {
        pump2Off();
      }
    } else {
      pump2Off();
    }

    // Update sensor data to Firebase
    Firebase.RTDB.setInt(&fbdo, "/sensors/waterLevel", tankPercent);
    Firebase.RTDB.setInt(&fbdo, "/sensors/moisture", soilMoisturePct);
    Firebase.RTDB.setInt(&fbdo, "/tank/percent", tankPercent);
  }
}
