#include <Wire.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <LiquidCrystal_I2C.h>
#include <DHT.h>
#include <ESP32Servo.h>
#include <PubSubClient.h>
#define NTP_SERVER "vn.pool.ntp.org"
#define UTC_OFFSET 25200
#define UTC_OFFSET_DST 0
#define DHTPIN 16
#define DHTTYPE DHT22
#define MQ_02 17
#define SERVO 5
#define HORN 13
#define BUZZER_CHANNEL 0
const int relayPins[] = {12, 14, 27, 26};
const int buttonPins[] = {25, 33, 32, 35};
const int pirPins[] = {15, 2, 0, 4};
bool relayStates[] = {false, false, false, false};
bool lastButtonStates[] = {LOW, LOW, LOW, LOW};
bool pirStates[] = {false, false, false, false};
LiquidCrystal_I2C LCD(0x27, 20, 4);
DHT dht(DHTPIN, DHTTYPE);
Servo myServo;
float temp = 0, humi = 0;
bool gasDetected = false;
bool doorState = false;
bool timeReady = false;
WiFiClientSecure espClient;
PubSubClient client(espClient);
const char* mqtt_server = "038f0834d7274c11aa3c080363ef4f76.s1.eu.hivemq.cloud";
const int mqtt_port = 8883;
const char* mqtt_user = "esp32client";
const char* mqtt_password = "Anhhai123@";
const char* mqtt_client_id = "ESP32Client_Hai_01";
const char* mqtt_topic_telemetry = "home/sensors";
const char* mqtt_topic_control = "home/control";
unsigned long lastMqttPublish = 0;
const long mqttPublishInterval = 1000;
unsigned long lastDHT = 0;
unsigned long lastLCD = 0;
unsigned long lastNTPRetry = 0;
void stopBuzzer() {
ledcWriteTone(BUZZER_CHANNEL, 0);
}
void playDoorOpenSound() {
ledcWriteTone(BUZZER_CHANNEL, 1200);
delay(120);
ledcWriteTone(BUZZER_CHANNEL, 1600);
delay(150);
stopBuzzer();
}
void playDoorCloseSound() {
ledcWriteTone(BUZZER_CHANNEL, 700);
delay(150);
ledcWriteTone(BUZZER_CHANNEL, 500);
delay(180);
stopBuzzer();
}
void publishTelemetry();
void setDeviceState(int device, int state) {
if (device >= 0 && device < 4) {
relayStates[device] = (state == 1);
digitalWrite(relayPins[device], relayStates[device] ? HIGH : LOW);
}
else if (device == 4) {
bool oldDoorState = doorState;
doorState = (state == 1);
// SỬA ĐỘ XOAY TẠI ĐÂY: Mở cửa xoay 180 độ, đóng xoay 0 độ
myServo.write(doorState ? 180 : 0);
if (doorState != oldDoorState) {
if (doorState) {
playDoorOpenSound();
} else {
playDoorCloseSound();
}
}
}
if (client.connected()) {
publishTelemetry();
}
}
void handleButton(int buttonPin, int relayPin, bool &relayState, bool &lastButtonState)
{
bool buttonState = digitalRead(buttonPin);
if (buttonState && !lastButtonState) {
relayState = !relayState;
digitalWrite(relayPin, relayState ? HIGH : LOW);
if (client.connected()) {
publishTelemetry();
}
}
lastButtonState = buttonState;
}
void handlePIR(int pirPin, int relayPin, bool &relayState) {
// PIR chỉ giám sát
}
void spinner() {
static int8_t counter = 0;
const char* glyphs = "-\\|/";
LCD.setCursor(19, 0);
LCD.print(glyphs[counter++]);
if (counter == 4) counter = 0;
}
bool syncTimeNow() {
struct tm timeinfo;
if (getLocalTime(&timeinfo, 3000)) {
timeReady = true;
return true;
}
timeReady = false;
return false;
}
void updateLCD() {
if (millis() - lastLCD < 1000) return;
lastLCD = millis();
LCD.clear();
if (timeReady) {
struct tm timeinfo;
if (getLocalTime(&timeinfo, 1000)) {
LCD.setCursor(0, 0);
LCD.print("Time: ");
LCD.print(&timeinfo, "%H:%M:%S");
LCD.setCursor(0, 1);
LCD.print("Date: ");
LCD.print(&timeinfo, "%d/%m/%Y");
} else {
timeReady = false;
LCD.setCursor(0, 0);
LCD.print("Time sync failed");
LCD.setCursor(0, 1);
LCD.print("Retrying...");
}
} else {
LCD.setCursor(0, 0);
LCD.print("No NTP time");
LCD.setCursor(0, 1);
LCD.print("Retrying...");
}
LCD.setCursor(0, 2);
LCD.print("T:");
LCD.print(temp, 1);
LCD.print("C H:");
LCD.print(humi, 1);
LCD.print("%");
LCD.setCursor(0, 3);
LCD.print("MQTT:");
LCD.print(client.connected() ? "OK " : "ERR");
LCD.print(" GAS:");
LCD.print(gasDetected ? "YES" : "NO ");
}
void callback(char* topic, byte* payload, unsigned int length) {
String message = "";
for (unsigned int i = 0; i < length; i++) {
message += (char)payload[i];
}
if (String(topic) == mqtt_topic_control) {
int deviceIndex = -1;
int deviceState = -1;
int deviceStart = message.indexOf("\"device\":");
if (deviceStart != -1) {
deviceStart += 9;
deviceIndex = message.substring(deviceStart).toInt();
}
int stateStart = message.indexOf("\"state\":");
if (stateStart != -1) {
stateStart += 8;
deviceState = message.substring(stateStart).toInt();
}
if (deviceIndex >= 0 && deviceIndex <= 4 && (deviceState == 0 || deviceState ==
1)) {
setDeviceState(deviceIndex, deviceState);
}
}
}
void reconnectMQTT() {
while (!client.connected()) {
if (client.connect(mqtt_client_id, mqtt_user, mqtt_password)) {
client.subscribe(mqtt_topic_control);
} else {
delay(5000);
}
}
}
void readDHT() {
float t = dht.readTemperature();
float h = dht.readHumidity();
if (!isnan(t) && !isnan(h)) {
temp = t;
humi = h;
}
}
void publishTelemetry() {
String payload = "{";
payload += "\"temperature\":" + String(temp, 1) + ",";
payload += "\"humidity\":" + String(humi, 1) + ",";
payload += "\"gas\":" + String(gasDetected ? 1 : 0) + ",";
payload += "\"device\":[";
for (int i = 0; i < 4; i++) {
payload += String(relayStates[i] ? 1 : 0);
payload += ",";
}
payload += String(doorState ? 1 : 0);
payload += "],";
payload += "\"pir\":[";
for (int i = 0; i < 4; i++) {
payload += String(pirStates[i] ? 1 : 0);
if (i < 3) payload += ",";
}
payload += "]}";
client.publish(mqtt_topic_telemetry, payload.c_str());
}
void setup() {
Serial.begin(115200);
dht.begin();
LCD.init();
LCD.backlight();
for (int i = 0; i < 4; i++) {
pinMode(relayPins[i], OUTPUT);
pinMode(buttonPins[i], INPUT_PULLDOWN);
pinMode(pirPins[i], INPUT);
digitalWrite(relayPins[i], LOW);
}
pinMode(MQ_02, INPUT);
pinMode(SERVO, OUTPUT);
ledcSetup(BUZZER_CHANNEL, 1000, 8);
ledcAttachPin(HORN, BUZZER_CHANNEL);
stopBuzzer();
myServo.attach(SERVO);
myServo.write(0);
WiFi.begin("Wokwi-GUEST", "", 6);
while (WiFi.status() != WL_CONNECTED) {
delay(250);
}
configTime(UTC_OFFSET, UTC_OFFSET_DST, NTP_SERVER);
syncTimeNow();
espClient.setInsecure();
client.setServer(mqtt_server, mqtt_port);
client.setCallback(callback);
readDHT();
}
void loop() {
if (millis() - lastDHT > 2000) {
lastDHT = millis();
readDHT();
}
for (int i = 0; i < 4; i++) {
pirStates[i] = (digitalRead(pirPins[i]) == HIGH);
// xử lý nút bấm tay
handleButton(buttonPins[i], relayPins[i], relayStates[i], lastButtonStates[i]);
// output relay = bật tay HOẶC PIR phát hiện chuyển động
bool actualOutput = relayStates[i] || pirStates[i];
digitalWrite(relayPins[i], actualOutput ? HIGH : LOW);
}
if (digitalRead(MQ_02) == HIGH) {
gasDetected = true;
ledcWriteTone(BUZZER_CHANNEL, 2200);
} else {
gasDetected = false;
stopBuzzer();
}
if (!client.connected()) {
reconnectMQTT();
}
client.loop();
if (millis() - lastMqttPublish > mqttPublishInterval) {
lastMqttPublish = millis();
publishTelemetry();
}
if (!timeReady && millis() - lastNTPRetry > 10000) {
lastNTPRetry = millis();
syncTimeNow();
}
updateLCD();
delay(10);
}