// SMART FRIDGE v2: items arrive from the phone scanner over Wi-Fi (MQTT).
// Libraries (Library Manager): Adafruit SSD1306, Adafruit GFX, RTClib,
//   PubSubClient (Nick O'Leary), ArduinoJson (v7).
// Edit the 3 lines below. FRIDGE_ID must match the ID typed in the phone app.
const char* WIFI_SSID = "YOUR_WIFI";
const char* WIFI_PASS = "YOUR_PASSWORD";
const char* FRIDGE_ID = "your-unique-fridge-id";   // make this long and random, it is your "password"

#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <RTClib.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <Preferences.h>

#define SDA_PIN 21
#define SCL_PIN 22
#define GREEN_LED 26
#define RED_LED 27
#define BUZZER 25
#define UP_BUTTON 18
#define DOWN_BUTTON 19
#define SELECT_BUTTON 23

Adafruit_SSD1306 display(128, 64, &Wire, -1);
RTC_DS3231 rtc;
WiFiClient net;
PubSubClient mqtt(net);
Preferences prefs;

struct Food { char name[16]; int year, month, day; };
const int MAX_FOODS = 20;
Food foods[MAX_FOODS];
int foodCount = 0;
int selectedFood = 0;

char tCmd[56], tList[56];
bool alarmMuted = false, buzzerState = false;
unsigned long lastBuzzerTime = 0, lastDisplayTime = 0, lastMqttTry = 0;
const unsigned long debounceDelay = 40, buzzerInterval = 500, displayInterval = 1000;

struct Button { int pin; bool lastReading, stableState; unsigned long lastChange; };
Button upButton = {UP_BUTTON, HIGH, HIGH, 0};
Button downButton = {DOWN_BUTTON, HIGH, HIGH, 0};
Button selectButton = {SELECT_BUTTON, HIGH, HIGH, 0};

bool buttonPressed(Button &b) {
  bool r = digitalRead(b.pin);
  if (r != b.lastReading) { b.lastChange = millis(); b.lastReading = r; }
  if (millis() - b.lastChange >= debounceDelay && r != b.stableState) {
    b.stableState = r;
    if (r == LOW) return true;
  }
  return false;
}

// ---------- storage ----------
void saveFoods() {
  prefs.begin("fridge", false);
  prefs.putInt("n", foodCount);
  prefs.putBytes("foods", foods, sizeof(foods));
  prefs.end();
}

void loadFoods() {
  prefs.begin("fridge", false);
  if (prefs.isKey("n")) {
    foodCount = constrain(prefs.getInt("n", 0), 0, MAX_FOODS);
    prefs.getBytes("foods", foods, sizeof(foods));
  } else {
    foodCount = 0;               // first boot: empty list
  }
  prefs.end();
}

// ---------- expiry logic ----------
int getRemainingDays(int i) {
  DateTime now = rtc.now();
  DateTime today(now.year(), now.month(), now.day());
  DateTime expiry(foods[i].year, foods[i].month, foods[i].day);
  TimeSpan diff = expiry - today;
  return diff.days();
}

const char* getFoodStatus(int days) {
  if (days < 0) return "EXPIRED!";
  if (days <= 2) return "USE SOON!";
  return "FRESH";
}

bool warningExists() {
  for (int i = 0; i < foodCount; i++)
    if (getRemainingDays(i) <= 2) return true;
  return false;
}

void updateLEDs() {
  bool w = warningExists();
  digitalWrite(RED_LED, w ? HIGH : LOW);
  digitalWrite(GREEN_LED, w ? LOW : HIGH);
}

void updateBuzzer() {
  if (!warningExists() || alarmMuted) { digitalWrite(BUZZER, LOW); buzzerState = false; return; }
  if (millis() - lastBuzzerTime >= buzzerInterval) {
    buzzerState = !buzzerState;
    digitalWrite(BUZZER, buzzerState);
    lastBuzzerTime = millis();
  }
}

// ---------- display ----------
void print2(int v) { if (v < 10) display.print("0"); display.print(v); }

void showFood() {
  DateTime now = rtc.now();
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.print("SMART FRIDGE");
  display.setCursor(84, 0);
  display.print(mqtt.connected() ? "ONLINE" : "OFFLINE");
  display.drawLine(0, 11, 127, 11, SSD1306_WHITE);
  display.setCursor(0, 14);
  display.print("Date: "); print2(now.day()); display.print("/"); print2(now.month()); display.print("/"); display.print(now.year());

  if (foodCount == 0) {
    display.setCursor(0, 32); display.print("No items yet.");
    display.setCursor(0, 44); display.print("Scan one on your phone");
    display.display();
    return;
  }
  if (selectedFood >= foodCount) selectedFood = 0;
  Food &f = foods[selectedFood];
  int days = getRemainingDays(selectedFood);

  display.setCursor(0, 25); display.print("Food: "); display.print(f.name);
  display.setCursor(0, 36); display.print("Expiry: "); print2(f.day); display.print("/"); print2(f.month); display.print("/"); display.print(f.year);
  display.setCursor(0, 47); display.print("Days left: "); display.print(days);
  display.setCursor(0, 57); display.print("Status: "); display.print(getFoodStatus(days));
  display.display();
}

// ---------- phone link (MQTT) ----------
void publishList() {
  String s = "[";
  for (int i = 0; i < foodCount; i++) {
    if (i) s += ",";
    s += "{\"n\":\""; s += foods[i].name;
    s += "\",\"y\":" + String(foods[i].year) + ",\"m\":" + String(foods[i].month) + ",\"d\":" + String(foods[i].day) + "}";
  }
  s += "]";
  mqtt.publish(tList, s.c_str(), true);   // retained: phone sees the list when it connects
}

void onMessage(char* topic, byte* payload, unsigned int len) {
  JsonDocument doc;
  if (deserializeJson(doc, payload, len)) return;

  if (doc["del"].is<int>()) {                         // {"del":2}
    int i = doc["del"];
    if (i < 0 || i >= foodCount) return;
    for (int j = i; j < foodCount - 1; j++) foods[j] = foods[j + 1];
    foodCount--;
  } else if (doc["n"].is<const char*>()) {                       // {"n":"MILK","y":2026,"m":12,"d":10}
    int y = doc["y"], m = doc["m"], d = doc["d"];
    if (y < 2020 || y > 2045 || m < 1 || m > 12 || d < 1 || d > 31) return;
    char nm[16];
    strlcpy(nm, doc["n"], sizeof(nm));
    for (char* c = nm; *c; c++) { *c = toupper(*c); if (*c == '"' || *c == '\\') *c = ' '; }
    int idx = -1;
    for (int k = 0; k < foodCount; k++) if (strcmp(foods[k].name, nm) == 0) idx = k;   // same name: update it
    if (idx < 0) { if (foodCount >= MAX_FOODS) return; idx = foodCount++; }
    strcpy(foods[idx].name, nm);
    foods[idx].year = y; foods[idx].month = m; foods[idx].day = d;
    selectedFood = idx;
  } else return;

  saveFoods();
  publishList();
  showFood();
}

void keepConnected() {
  static unsigned long lastLog = 0, lastWifiTry = 0;
  if (millis() - lastLog > 5000) {
    lastLog = millis();
    Serial.print("WiFi status: "); Serial.print(WiFi.status());
    Serial.print("  MQTT state: "); Serial.println(mqtt.state());
  }
  if (WiFi.status() != WL_CONNECTED) {
    if (millis() - lastWifiTry > 15000) {
      lastWifiTry = millis();
      WiFi.disconnect();
      WiFi.begin(WIFI_SSID, WIFI_PASS);
    }
    return;
  }
  if (!mqtt.connected() && millis() - lastMqttTry > 5000) {
    lastMqttTry = millis();
    String id = "fridge-" + String((uint32_t)ESP.getEfuseMac(), HEX);
    if (mqtt.connect(id.c_str())) { mqtt.subscribe(tCmd); publishList(); }
  }
  mqtt.loop();
}

void updateButtons() {
  if (buttonPressed(upButton) && foodCount) { selectedFood = (selectedFood + 1) % foodCount; showFood(); }
  if (buttonPressed(downButton) && foodCount) { selectedFood = (selectedFood - 1 + foodCount) % foodCount; showFood(); }
  if (buttonPressed(selectButton)) {
    alarmMuted = !alarmMuted; buzzerState = false; digitalWrite(BUZZER, LOW);
    Serial.println(alarmMuted ? "Buzzer mute: ON" : "Buzzer mute: OFF");
    showFood();
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(GREEN_LED, OUTPUT); pinMode(RED_LED, OUTPUT); pinMode(BUZZER, OUTPUT);
  pinMode(UP_BUTTON, INPUT_PULLUP); pinMode(DOWN_BUTTON, INPUT_PULLUP); pinMode(SELECT_BUTTON, INPUT_PULLUP);
  digitalWrite(GREEN_LED, LOW); digitalWrite(RED_LED, LOW); digitalWrite(BUZZER, LOW);

  Wire.begin(SDA_PIN, SCL_PIN);
  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) { Serial.println("OLED NOT FOUND!"); while (true) delay(100); }
  if (!rtc.begin()) {
    display.clearDisplay(); display.setTextColor(SSD1306_WHITE); display.setCursor(0, 20);
    display.println("RTC NOT FOUND!"); display.display();
    while (true) delay(100);
  }
  if (rtc.lostPower()) rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));

  loadFoods();

  snprintf(tCmd, sizeof(tCmd), "smartfridge/%s/cmd", FRIDGE_ID);
  snprintf(tList, sizeof(tList), "smartfridge/%s/list", FRIDGE_ID);
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);          // non-blocking: buttons work even offline
  mqtt.setServer("broker.hivemq.com", 1883);
  mqtt.setBufferSize(1536);
  mqtt.setSocketTimeout(3);
  mqtt.setCallback(onMessage);

  display.clearDisplay(); display.setTextSize(1); display.setTextColor(SSD1306_WHITE);
  display.setCursor(15, 20); display.println("SMART FRIDGE");
  display.setCursor(20, 35); display.println("SYSTEM READY");
  display.display();
  delay(2000);
  showFood();
  updateLEDs();
  Serial.println("SMART FRIDGE STARTED");
}

void loop() {
  updateButtons();
  keepConnected();
  updateLEDs();
  updateBuzzer();
  if (millis() - lastDisplayTime >= displayInterval) { showFood(); lastDisplayTime = millis(); }
}
