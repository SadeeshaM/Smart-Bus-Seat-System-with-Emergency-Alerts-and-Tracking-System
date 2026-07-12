#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <HardwareSerial.h>
#include <MPU6050.h>

LiquidCrystal_I2C lcd(0x27, 20, 4);
MPU6050 mpu;

// FSR
const int fsrPins[3] = {33, 32, 35};
const int totalSeats = 6;
int fsrValues[3] = {0, 0, 0};
int fsrThreshold = 100;

// SIM808
HardwareSerial sim808(1);

// WiFi
const char* ssid = "Dialog 4G Sadee";
const char* password = "Sadeesha@20050";

// Panic + buzzer
char phone_no[] = "+94742583111";
const int panicSwitchPin = 15;
const int buzzerPin = 18;

// Firebase
String firebaseURL = "https://yamu-lankaaa-default-rtdb.firebaseio.com/location.json";

// GPS / SMS
String lastLat = "0";
String lastLng = "0";
bool panicSmsSent = false;
bool accidentSmsSent = false;

// Timers
unsigned long lastFirebaseUpdate = 0;
const long updateInterval = 5000;

bool accidentDetected = false;

void setup() {
  Serial.begin(115200);
  delay(1000);

  Wire.begin(21, 22);

  lcd.init();
  lcd.backlight();
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Bus System");
  lcd.setCursor(0, 1);
  lcd.print("Starting...");
  delay(1500);

  for (int i = 0; i < 3; i++) {
    pinMode(fsrPins[i], INPUT);
  }

  pinMode(panicSwitchPin, INPUT_PULLUP);
  pinMode(buzzerPin, OUTPUT);
  digitalWrite(buzzerPin, LOW);

  WiFi.begin(ssid, password);
  Serial.print("Connecting WiFi");
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Connecting WiFi");

  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }

  Serial.println();
  Serial.println("WiFi Connected!");
  Serial.println(WiFi.localIP());

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("WiFi Connected");
  delay(1500);

  sim808.begin(9600, SERIAL_8N1, 4, 5);
  delay(3000);

  sendAT("AT", 1000);
  sendAT("AT+CMGF=1", 1000);
  sendAT("AT+CGNSPWR=1", 2000);

  Serial.println("Initializing MPU6050...");
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Init MPU6050");

  mpu.initialize();

  if (mpu.testConnection()) {
    Serial.println("MPU6050 connected successfully");
    lcd.setCursor(0, 1);
    lcd.print("MPU OK");
  } else {
    Serial.println("MPU6050 connection failed");
    lcd.setCursor(0, 1);
    lcd.print("MPU FAIL");
  }

  delay(1500);

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("System Ready");
  delay(1500);

  Serial.println("System Ready");
}

void loop() {
  int occupied = 0;
  for (int i = 0; i < 3; i++) {
    fsrValues[i] = analogRead(fsrPins[i]);

    Serial.print("FSR");
    Serial.print(i + 1);
    Serial.print(": ");
    Serial.print(fsrValues[i]);
    Serial.print("  ");

    if (fsrValues[i] > fsrThreshold) {
      occupied++;
    }
  }
  Serial.println();

  int availableSeats = totalSeats - occupied;

  bool panicPressed = (digitalRead(panicSwitchPin) == LOW);

  accidentDetected = checkAccident();

  if (panicPressed || accidentDetected) {
    digitalWrite(buzzerPin, HIGH);
  } else {
    digitalWrite(buzzerPin, LOW);
  }

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Seats:");
  lcd.print(availableSeats);

  if (panicPressed) {
    lcd.setCursor(0, 1);
    lcd.print("PANIC ALERT");
  } 
  else if (accidentDetected) {
    lcd.setCursor(0, 1);
    lcd.print("ACCIDENT ALERT");
  } 
  else {
    lcd.setCursor(0, 1);
    lcd.print("Normal");
  }

  // Panic SMS
  if (panicPressed && !panicSmsSent) {
    getGPS();
    sendSMS("PANIC ALERT! Bus panic button pressed.");
    panicSmsSent = true;
  }

  if (!panicPressed) {
    panicSmsSent = false;
  }

  // Accident SMS
  if (accidentDetected && !accidentSmsSent) {
    getGPS();
    sendSMS("ACCIDENT ALERT! Sudden impact detected in bus.");
    accidentSmsSent = true;
  }

  if (!accidentDetected) {
    accidentSmsSent = false;
  }

  if (millis() - lastFirebaseUpdate >= updateInterval) {
    lastFirebaseUpdate = millis();
    getGPS();
    sendToFirebase(lastLat, lastLng, panicPressed, accidentDetected, availableSeats);
  }

  delay(500);
}

void sendAT(String cmd, int waitTime) {
  sim808.println(cmd);
  delay(waitTime);

  while (sim808.available()) {
    Serial.write(sim808.read());
  }
}

void sendSMS(String alertText) {
  sim808.print("AT+CMGS=\"");
  sim808.print(phone_no);
  sim808.println("\"");
  delay(1000);

  String message = alertText + "\n";
  message += "Location:\n";
  message += "https://www.google.com/maps?q=" + lastLat + "," + lastLng;

  sim808.print(message);
  delay(500);
  sim808.write(26);
  delay(5000);

  Serial.println("SMS Sent!");
}

void getGPS() {
  sim808.println("AT+CGNSINF");
  delay(2000);

  String response = "";
  while (sim808.available()) {
    response += (char)sim808.read();
  }

  Serial.println("GPS RAW RESPONSE:");
  Serial.println(response);

  int startIndex = response.indexOf("+CGNSINF:");
  if (startIndex == -1) {
    Serial.println("No GPS response found");
    return;
  }

  int lineEnd = response.indexOf("\n", startIndex);
  String gpsLine;

  if (lineEnd != -1) {
    gpsLine = response.substring(startIndex, lineEnd);
  } else {
    gpsLine = response.substring(startIndex);
  }

  int colonIndex = gpsLine.indexOf(":");
  if (colonIndex == -1) return;

  String data = gpsLine.substring(colonIndex + 1);
  data.trim();

  String fields[20];
  int fieldIndex = 0;
  int lastIndex = 0;

  for (int i = 0; i < data.length(); i++) {
    if (data.charAt(i) == ',') {
      fields[fieldIndex++] = data.substring(lastIndex, i);
      lastIndex = i + 1;
      if (fieldIndex >= 20) break;
    }
  }

  if (fieldIndex < 19 && lastIndex < data.length()) {
    fields[fieldIndex++] = data.substring(lastIndex);
  }

  if (fields[1] == "1") {
    lastLat = fields[3];
    lastLng = fields[4];
    Serial.print("GPS FIXED: ");
    Serial.print(lastLat);
    Serial.print(", ");
    Serial.println(lastLng);
  } else {
    Serial.println("GPS not fixed yet");
  }
}

void sendToFirebase(String lat, String lng, bool panic, bool accident, int seats) {
  if (WiFi.status() == WL_CONNECTED) {
    HTTPClient http;
    http.begin(firebaseURL);
    http.addHeader("Content-Type", "application/json");

    unsigned long ts = millis() / 1000;

   String seat1 = (fsrValues[0] > fsrThreshold) ? "occupied" : "available";
String seat2 = (fsrValues[1] > fsrThreshold) ? "occupied" : "available";
String seat3 = (fsrValues[2] > fsrThreshold) ? "occupied" : "available";
String seat4 = "available";
String seat5 = "available";
String seat6 = "available";

String json = "{";
json += "\"lat\":\"" + lat + "\",";
json += "\"lng\":\"" + lng + "\",";
json += "\"panic\":" + String(panic ? "true" : "false") + ",";
json += "\"accident\":" + String(accident ? "true" : "false") + ",";
json += "\"availableSeats\":" + String(seats) + ",";
json += "\"totalSeats\":6,";
json += "\"seat1\":\"" + seat1 + "\",";
json += "\"seat2\":\"" + seat2 + "\",";
json += "\"seat3\":\"" + seat3 + "\",";
json += "\"seat4\":\"" + seat4 + "\",";
json += "\"seat5\":\"" + seat5 + "\",";
json += "\"seat6\":\"" + seat6 + "\",";
json += "\"timestamp\":" + String(ts);
json += "}";
    Serial.println("Sending to Firebase:");
    Serial.println(json);

    int httpResponseCode = http.POST(json);

    if (httpResponseCode == 200 || httpResponseCode == 201) {
  Serial.print("Firebase push SUCCESS, code: ");
  Serial.println(httpResponseCode);
}
else {
  Serial.print("Firebase push FAILED, code: ");
  Serial.println(httpResponseCode);

  String response = http.getString();
  Serial.println("Firebase Response:");
  Serial.println(response);
}

    http.end();
  } else {
    Serial.println("WiFi disconnected!");
  }
}

bool checkAccident() {
  int16_t ax, ay, az;
  static float lastTotal = 1.0;

  mpu.getAcceleration(&ax, &ay, &az);

  float ax_g = ax / 16384.0;
  float ay_g = ay / 16384.0;
  float az_g = az / 16384.0;

  float totalAcc = sqrt((ax_g * ax_g) + (ay_g * ay_g) + (az_g * az_g));
  float change = abs(totalAcc - lastTotal);

  lastTotal = totalAcc;

  Serial.print("Accel X: ");
  Serial.print(ax_g);
  Serial.print("  Y: ");
  Serial.print(ay_g);
  Serial.print("  Z: ");
  Serial.print(az_g);
  Serial.print("  Total g: ");
  Serial.print(totalAcc);
  Serial.print("  Change: ");
  Serial.println(change);

  if (totalAcc > 2.0 || change > 1.0) {
    Serial.println("ACCIDENT DETECTED!");
    return true;
  }

  return false;
}