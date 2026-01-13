#include <WiFi.h>
#include <PubSubClient.h>
#include <DHT.h>
#include <ArduinoJson.h>

/* ================= RELAY LOGIC ================= */
#define RELAY_ON  HIGH
#define RELAY_OFF LOW

/* ================= WIFI ================= */
const char* ssid = "COFE_B";
const char* password = "COFE12345B";

/* ================= MQTT ================= */
const char* mqtt_server = "103.211.202.131";
const int   mqtt_port   = 1883;
const char* mqtt_user   = "root";
const char* mqtt_pass   = "AcceptIt@123";

/* ================= DEVICE ================= */
const char* DEVICE_ID = "B120000";

/* ================= TOPICS ================= */
String topic_cmd    = "home/" + String(DEVICE_ID) + "/command";
String topic_status = "home/" + String(DEVICE_ID) + "/status";

/* ================= PINS (UNCHANGED) ================= */
#define MODE_PIN    13

#define BTN_LIGHT   14
#define BTN_FAN     27
#define BTN_AC      26

#define RELAY_LIGHT 25
#define RELAY_FAN   33
#define RELAY_AC    32

#define PIR_PIN     4
#define IR_PIN      16
#define DHT_PIN     17

/* ================= DHT ================= */
#define DHTTYPE DHT11
DHT dht(DHT_PIN, DHTTYPE);

/* ================= OBJECTS ================= */
WiFiClient espClient;
PubSubClient client(espClient);

/* ================= GLOBALS ================= */
bool automationMode = false;

bool lastLightBtn = HIGH;
bool lastFanBtn   = HIGH;
bool lastACBtn    = HIGH;

unsigned long lastMotionTime = 0;
const unsigned long LIGHT_DELAY = 5000;

unsigned long lastHeartbeat = 0;
const unsigned long HEARTBEAT_INTERVAL = 30000; // 30 sec

//STATUS
void publishOnlineStatus(bool online) {
  StaticJsonDocument<200> doc;
  doc["device_id"] = DEVICE_ID;
  doc["online"] = online;

  char buffer[200];
  serializeJson(doc, buffer);

  client.publish(topic_status.c_str(), buffer, true);

  Serial.print("STATUS → ");
  Serial.println(online ? "ONLINE" : "OFFLINE");
}

/* ================= WIFI ================= */
void connectWiFi() {
  Serial.print("Connecting WiFi");
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500); Serial.print(".");
  }
  Serial.println("\nWiFi Connected");
}

/* ================= MQTT CALLBACK (JSON) ================= */
void mqttCallback(char* topic, byte* payload, unsigned int length) {

  Serial.print("MQTT RAW: ");
  for (int i = 0; i < length; i++) Serial.print((char)payload[i]);
  Serial.println();

  if (automationMode) {
    Serial.println("MQTT IGNORED (AUTOMATION MODE)");
    return;
  }

  StaticJsonDocument<256> doc;
  DeserializationError err = deserializeJson(doc, payload, length);

  if (err) {
    Serial.println("JSON PARSE ERROR");
    return;
  }

  int sw  = doc["switch_no"];
  int cmd = doc["cmd"];

  Serial.print("SWITCH: ");
  Serial.print(sw);
  Serial.print(" CMD: ");
  Serial.println(cmd);

  bool relayState = (cmd == 100);

  if (sw == 1) {
    digitalWrite(RELAY_LIGHT, relayState ? RELAY_ON : RELAY_OFF);
    Serial.println("LIGHT UPDATED");
  }
  else if (sw == 2) {
    digitalWrite(RELAY_FAN, relayState ? RELAY_ON : RELAY_OFF);
    Serial.println("FAN UPDATED");
  }
  else if (sw == 3) {
    digitalWrite(RELAY_AC, relayState ? RELAY_ON : RELAY_OFF);
    Serial.println("AC UPDATED");
  }
}

/* ================= MQTT CONNECT ================= */
void connectMQTT() {
  while (!client.connected()) {
    Serial.print("Connecting MQTT...");
    if (client.connect(DEVICE_ID, mqtt_user, mqtt_pass)) {
      Serial.println("connected");
      client.subscribe(topic_cmd.c_str());
    } else {
      Serial.println("failed");
      delay(3000);
    }
  } // <- closes while loop

} // <- closes connectMQTT()

/* ================= SETUP ================= */
void setup() {
  Serial.begin(115200);
  delay(1000);

  pinMode(MODE_PIN, INPUT_PULLUP);

  pinMode(BTN_LIGHT, INPUT_PULLUP);
  pinMode(BTN_FAN,   INPUT_PULLUP);
  pinMode(BTN_AC,    INPUT_PULLUP);

  pinMode(RELAY_LIGHT, OUTPUT);
  pinMode(RELAY_FAN,   OUTPUT);
  pinMode(RELAY_AC,    OUTPUT);

  digitalWrite(RELAY_LIGHT, RELAY_OFF);
  digitalWrite(RELAY_FAN,   RELAY_OFF);
  digitalWrite(RELAY_AC,    RELAY_OFF);

  pinMode(PIR_PIN, INPUT);
  pinMode(IR_PIN, INPUT);

  dht.begin();

  connectWiFi();
  client.setServer(mqtt_server, mqtt_port);
  client.setCallback(mqttCallback);

  Serial.println("SYSTEM READY");
}

/* ================= LOOP ================= */
void loop() {
  if (!client.connected()) connectMQTT();
  client.loop();

  automationMode = (digitalRead(MODE_PIN) == LOW);
  Serial.println(automationMode ? "MODE: AUTOMATION" : "MODE: MANUAL");

  if (automationMode) automationLogic();
  else manualLogic();

  delay(500);

  if (millis() - lastHeartbeat > HEARTBEAT_INTERVAL) {
    publishOnlineStatus(true);
    lastHeartbeat = millis();
  }
}

/* ================= MANUAL MODE ================= */
void manualLogic() {
  handleButton(BTN_LIGHT, RELAY_LIGHT, lastLightBtn, "LIGHT");
  handleButton(BTN_FAN,   RELAY_FAN,   lastFanBtn,   "FAN");
  handleButton(BTN_AC,    RELAY_AC,    lastACBtn,    "AC");
}

/* ================= AUTOMATION MODE ================= */
void automationLogic() {

  bool motion = digitalRead(PIR_PIN) || digitalRead(IR_PIN);

  if (motion) {
    digitalWrite(RELAY_LIGHT, RELAY_ON);
    lastMotionTime = millis();
    Serial.println("AUTO: LIGHT ON (MOTION)");
  }
  else if (millis() - lastMotionTime > LIGHT_DELAY) {
    digitalWrite(RELAY_LIGHT, RELAY_OFF);
    Serial.println("AUTO: LIGHT OFF (NO MOTION)");
  }

  float temp = dht.readTemperature();
  if (isnan(temp)) {
    Serial.println("DHT ERROR");
    return;
  }

  Serial.print("TEMP: "); Serial.println(temp);

  if (temp < 20) {
    digitalWrite(RELAY_FAN, RELAY_OFF);
    digitalWrite(RELAY_AC, RELAY_OFF);
    Serial.println("AUTO: <20 → FAN OFF, AC OFF");
  }
  else if (temp < 30) {
    digitalWrite(RELAY_FAN, RELAY_ON);
    digitalWrite(RELAY_AC, RELAY_OFF);
    Serial.println("AUTO: 20–29 → FAN ON, AC OFF");
  }
  else {
    digitalWrite(RELAY_FAN, RELAY_ON);
    digitalWrite(RELAY_AC, RELAY_ON);
    Serial.println("AUTO: >=30 → FAN ON, AC ON");
  }
}

/* ================= BUTTON HANDLER ================= */
void handleButton(int btn, int relay, bool &last, const char* name) {
  bool cur = digitalRead(btn);
  if (cur == LOW && last == HIGH) {
    digitalWrite(relay,
      digitalRead(relay) == RELAY_OFF ? RELAY_ON : RELAY_OFF);
    Serial.print("MANUAL BUTTON: ");
    Serial.println(name);
    delay(250);
  }
  last = cur;
}
