#include <ESP8266WiFi.h>
#include <PubSubClient.h>

// ---- 1. Wi-Fi Credentials (ESP-12E supports 2.4 GHz only) ----
const char* WIFI_SSID = "YOUR_WIFI_NAME";
const char* WIFI_PASS = "YOUR_WIFI_PASSWORD";

// ---- 2. MQTT Settings (must match GitHub Pages dashboard) ----
const char* MQTT_BROKER = "broker.emqx.io";
const uint16_t MQTT_PORT = 1883;
const char* TOPIC_ID = "ir-music-94a7c2e1";  // Change to your own unique ID for privacy

// ---- 3. Pin Connections (NodeMCU / ESP-12E) ----
#ifndef D1
#define D1 5   // GPIO5
#endif
#ifndef D2
#define D2 4   // GPIO4
#endif

const int IR_PIN = D2;      // IR Sensor OUT -> D2 (GPIO4)
const int BUZZER_PIN = D1;  // Buzzer (+) -> D1 (GPIO5), (-) -> G (GND)

// Set to false for a PASSIVE buzzer (plays musical notes).
// Set to true for an ACTIVE buzzer (plays rhythmic beeps matching the song).
const bool USE_ACTIVE_BUZZER = false;

// Most IR obstacle sensors (FC-51 / LM393) output LOW when detecting an object.
// If Serial Monitor shows HIGH when your hand is in front, change LOW to HIGH.
const int IR_DETECT_LEVEL = LOW;

// ---- Musical notes (Hz) ----
// Octave 6 (1047-1568 Hz) is much louder on small 3.3V passive piezo buzzers!
#define REST    0
#define NOTE_C6 1047
#define NOTE_D6 1175
#define NOTE_E6 1319
#define NOTE_F6 1397
#define NOTE_G6 1568

struct Note {
  uint16_t freq;
  uint16_t ms;
};

// Melody: Ode to Joy
const Note MELODY[] = {
  {NOTE_E6, 280}, {NOTE_E6, 280}, {NOTE_F6, 280}, {NOTE_G6, 280},
  {NOTE_G6, 280}, {NOTE_F6, 280}, {NOTE_E6, 280}, {NOTE_D6, 280},
  {NOTE_C6, 280}, {NOTE_C6, 280}, {NOTE_D6, 280}, {NOTE_E6, 280},
  {NOTE_E6, 420}, {NOTE_D6, 140}, {NOTE_D6, 560},

  {NOTE_E6, 280}, {NOTE_E6, 280}, {NOTE_F6, 280}, {NOTE_G6, 280},
  {NOTE_G6, 280}, {NOTE_F6, 280}, {NOTE_E6, 280}, {NOTE_D6, 280},
  {NOTE_C6, 280}, {NOTE_C6, 280}, {NOTE_D6, 280}, {NOTE_E6, 280},
  {NOTE_D6, 420}, {NOTE_C6, 140}, {NOTE_C6, 560},

  {REST, 250}
};
const int MELODY_LEN = sizeof(MELODY) / sizeof(MELODY[0]);

WiFiClient wifiClient;
PubSubClient mqttClient(wifiClient);

char statusTopic[96];
char onlineTopic[96];
char cmdTopic[96];
char clientId[48];

enum Mode { MODE_AUTO, MODE_ON, MODE_OFF };
Mode currentMode = MODE_AUTO;

int lastReading = HIGH;
int rawIr = HIGH;
unsigned long lastDebounceMs = 0;

bool isDetected = false;
bool isPlaying = false;
unsigned long detectionCount = 0;

int currentNote = 0;
bool inGap = false;
unsigned long noteStartMs = 0;
unsigned long notePlayMs = 0;
unsigned long noteTotalMs = 0;

unsigned long lastMqttAttemptMs = 0;
unsigned long lastHeartbeatMs = 0;
bool statusDirty = false;
bool lastWifiConnected = false;

const char* modeName(Mode m) {
  switch (m) {
    case MODE_ON: return "on";
    case MODE_OFF: return "off";
    default: return "auto";
  }
}

void buzzerOff() {
  if (USE_ACTIVE_BUZZER) {
    digitalWrite(BUZZER_PIN, LOW);
  } else {
    noTone(BUZZER_PIN);
    digitalWrite(BUZZER_PIN, LOW);
  }
}

void buzzerNoteOn(uint16_t freq) {
  if (freq == 0) {
    buzzerOff();
    return;
  }
  if (USE_ACTIVE_BUZZER) {
    digitalWrite(BUZZER_PIN, HIGH);
  } else {
    tone(BUZZER_PIN, freq);
  }
}

void playStartupChime() {
  const uint16_t chime[] = {NOTE_C6, NOTE_E6, NOTE_G6};
  for (int i = 0; i < 3; i++) {
    buzzerNoteOn(chime[i]);
    delay(160);
    buzzerOff();
    delay(60);
  }
}

void startNote(int idx) {
  const Note& n = MELODY[idx];
  buzzerNoteOn(n.freq);
  inGap = false;
  noteStartMs = millis();
  notePlayMs = (n.ms * 85UL) / 100UL;  // 85% tone, 15% gap between notes
  noteTotalMs = n.ms;
}

void stopMusic() {
  buzzerOff();
  isPlaying = false;
  currentNote = 0;
  inGap = false;
  statusDirty = true;
  Serial.println("Music STOPPED");
}

void updateMusic(bool triggered) {
  if (currentMode == MODE_OFF) {
    if (isPlaying) stopMusic();
    return;
  }

  if (currentMode == MODE_ON) {
    if (!isPlaying) {
      isPlaying = true;
      currentNote = 0;
      startNote(0);
      statusDirty = true;
      Serial.println("Music STARTED (remote play)");
    }
  } else {
    if (!isPlaying) {
      if (triggered) {
        isPlaying = true;
        currentNote = 0;
        startNote(0);
        statusDirty = true;
        Serial.println("Music STARTED (IR triggered)");
      }
      return;
    }
  }

  unsigned long elapsed = millis() - noteStartMs;

  if (!inGap && elapsed >= notePlayMs) {
    buzzerOff();
    inGap = true;
  }

  if (elapsed >= noteTotalMs) {
    int nextNote = currentNote + 1;
    if (nextNote >= MELODY_LEN) {
      if (currentMode == MODE_ON || triggered) {
        currentNote = 0;
        startNote(0);
      } else {
        stopMusic();
      }
    } else {
      currentNote = nextNote;
      startNote(currentNote);
    }
  }
}

void publishStatus() {
  if (!mqttClient.connected()) return;

  char json[160];
  snprintf(
    json,
    sizeof(json),
    "{\"detected\":%s,\"raw\":\"%s\",\"playing\":%s,\"mode\":\"%s\",\"count\":%lu}",
    isDetected ? "true" : "false",
    rawIr == HIGH ? "HIGH" : "LOW",
    isPlaying ? "true" : "false",
    modeName(currentMode),
    detectionCount
  );

  mqttClient.publish(statusTopic, json, true);  // retained for instant dashboard load
  lastHeartbeatMs = millis();
  statusDirty = false;
}

void onMqttMessage(char* topic, byte* payload, unsigned int length) {
  char msg[32];
  unsigned int copyLen = (length < sizeof(msg) - 1) ? length : sizeof(msg) - 1;
  memcpy(msg, payload, copyLen);
  msg[copyLen] = '\0';

  while (copyLen > 0 && (msg[copyLen - 1] == ' ' || msg[copyLen - 1] == '\r' || msg[copyLen - 1] == '\n')) {
    msg[--copyLen] = '\0';
  }

  char* cmd = msg;
  while (*cmd == ' ' || *cmd == '\t') {
    cmd++;
  }

  Serial.print("MQTT cmd received: ");
  Serial.println(cmd);

  if (strcmp(cmd, "auto") == 0) {
    currentMode = MODE_AUTO;
    statusDirty = true;
  } else if (strcmp(cmd, "on") == 0) {
    currentMode = MODE_ON;
    statusDirty = true;
  } else if (strcmp(cmd, "off") == 0) {
    currentMode = MODE_OFF;
    statusDirty = true;
  } else if (strcmp(cmd, "reset") == 0) {
    detectionCount = 0;
    statusDirty = true;
  }
}

void maintainConnections() {
  bool wifiConnected = (WiFi.status() == WL_CONNECTED);
  if (wifiConnected != lastWifiConnected) {
    lastWifiConnected = wifiConnected;
    if (wifiConnected) {
      Serial.print("Wi-Fi connected! IP: ");
      Serial.println(WiFi.localIP());
    } else {
      Serial.println("Wi-Fi disconnected (local sensor + music keep running)");
    }
  }

  if (!wifiConnected) return;

  if (!mqttClient.connected()) {
    unsigned long now = millis();
    if (now - lastMqttAttemptMs >= 3000) {
      lastMqttAttemptMs = now;
      Serial.print("Connecting to MQTT broker ");
      Serial.print(MQTT_BROKER);
      Serial.print("... ");

      if (mqttClient.connect(clientId, onlineTopic, 0, true, "offline")) {
        Serial.println("connected!");
        mqttClient.publish(onlineTopic, "online", true);
        mqttClient.subscribe(cmdTopic);
        publishStatus();
      } else {
        Serial.print("failed, rc=");
        Serial.println(mqttClient.state());
      }
    }
  } else {
    mqttClient.loop();
  }
}

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println("\n--- ESP-12E IR Music Alarm (MQTT + GitHub Pages) ---");

  pinMode(IR_PIN, INPUT_PULLUP);
  pinMode(BUZZER_PIN, OUTPUT);
  buzzerOff();

  lastReading = digitalRead(IR_PIN);
  rawIr = lastReading;
  isDetected = (rawIr == IR_DETECT_LEVEL);

  Serial.println("Playing loud startup chime (C6-E6-G6)...");
  playStartupChime();

  snprintf(statusTopic, sizeof(statusTopic), "esp12e/%s/status", TOPIC_ID);
  snprintf(onlineTopic, sizeof(onlineTopic), "esp12e/%s/online", TOPIC_ID);
  snprintf(cmdTopic, sizeof(cmdTopic), "esp12e/%s/cmd", TOPIC_ID);
  snprintf(clientId, sizeof(clientId), "esp12e-%06X", ESP.getChipId());

  Serial.print("MQTT status topic: ");
  Serial.println(statusTopic);
  Serial.print("MQTT cmd topic:    ");
  Serial.println(cmdTopic);

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  Serial.println("Connecting to Wi-Fi in background...");

  mqttClient.setServer(MQTT_BROKER, MQTT_PORT);
  mqttClient.setBufferSize(256);
  mqttClient.setCallback(onMqttMessage);
}

void loop() {
  maintainConnections();

  int reading = digitalRead(IR_PIN);
  if (reading != lastReading) {
    lastDebounceMs = millis();
    lastReading = reading;
  }

  if ((millis() - lastDebounceMs) >= 40 && reading != rawIr) {
    rawIr = reading;
    statusDirty = true;
    Serial.print("IR raw pin D2 = ");
    Serial.println(rawIr == HIGH ? "HIGH" : "LOW");

    bool detectedNow = (rawIr == IR_DETECT_LEVEL);
    if (detectedNow != isDetected) {
      isDetected = detectedNow;
      if (isDetected) {
        detectionCount++;
        Serial.print("Object DETECTED! Count: ");
        Serial.println(detectionCount);
      } else {
        Serial.println("Clear");
      }
    }
  }

  updateMusic(isDetected);

  if (mqttClient.connected() && (statusDirty || (millis() - lastHeartbeatMs >= 15000))) {
    publishStatus();
  }
}
