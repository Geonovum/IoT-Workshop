/*
 * IoT Sensor Project - Step 9: MQTT
 * 
 * This Arduino sketch implements a comprehensive IoT sensor system that:
 * - Connects to WiFi and listen to MQTT messages
 * 
 * Hardware: XIAO ESP32 C3 with various sensors
 * Author: IoT Project
 * Date: aug 2025
 */

#include <WiFi.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include "mqtt_client.h"
#include "esp_crt_bundle.h"
#include "../arduino_secrets.h"

const char* MQTT_URI = "wss://stapi.delathouwer.me/mqtt";
const char* MQTT_TOPIC = "v2.0/Tasks?$expand=TaskingCapability($expand=Thing)";

const char* HA_URL       = "http://192.168.30.30:8123";

// Adjust to match your ESP32-C3 board's LED or relay pin (GPIO 8 is onboard LED on many C3 SuperMini boards)
#define USER_LED 15  // Built-in yellow LED on XIAO ESP32-C6

#define MY_THING_ID 1
const int STATUS_CAPABILITY_ID = 1;  // on/off switch
const int DIMMER_CAPABILITY_ID = 2;  // dimmable light

esp_mqtt_client_handle_t mqttClient = nullptr;

void callHomeAssistantDimmer(bool turnOn, int brightnessPct = -1) {
  if (WiFi.status() != WL_CONNECTED) return;

  HTTPClient http;
  String entity = String(HA_ENTITY_BRIGHTNESS_ID);
  String domain = entity.substring(0, entity.indexOf('.'));
  String service = turnOn ? "turn_on" : "turn_off";
  String url = String(HA_URL) + "/api/services/" + domain + "/" + service;

  http.begin(url);
  http.addHeader("Authorization", "Bearer " + String(HA_TOKEN));
  http.addHeader("Content-Type", "application/json");

  String body = "{\"entity_id\":\"" + entity + "\"";
  if (turnOn && brightnessPct >= 0) {
    brightnessPct = constrain(brightnessPct, 0, 100);
    body += ",\"brightness_pct\":" + String(brightnessPct);
  }
  body += "}";

  int httpCode = http.POST(body);
  Serial.printf("HA Dimmer [%s] response: %d\n", service.c_str(), httpCode);
  http.end();
}

void callHomeAssistantLamp(bool turnOn) {
  if (WiFi.status() != WL_CONNECTED) return;

  HTTPClient http;
  
  // Automatically pick "light" or "switch" domain from HA_ENTITY_ID
  String entity = String(HA_ENTITY_STATUS_ID);
  String domain = entity.substring(0, entity.indexOf('.'));
  String service = turnOn ? "turn_on" : "turn_off";
  
  String url = String(HA_URL) + "/api/services/" + domain + "/" + service;

  http.begin(url);
  http.addHeader("Authorization", "Bearer " + String(HA_TOKEN));
  http.addHeader("Content-Type", "application/json");

  String body = "{\"entity_id\":\"" + entity + "\"}";
  auto httpResponseCode = http.POST(body);

  if (httpResponseCode > 0) {
    Serial.printf("HA API [%s] response: %d\n", service.c_str(), httpResponseCode);
  } else {
    Serial.printf("HA API error: %s\n", http.errorToString(httpResponseCode).c_str());
  }

  http.end();
}

// --- Handle Incoming SensorThings v2.0 Task JSON ---
void handleTaskPayload(const char* payload, int len) {
  JsonDocument doc;
  DeserializationError error = deserializeJson(doc, payload, len);

  if (error) {
    Serial.print("JSON parse failed: ");
    Serial.println(error.c_str());
    return;
  }

  // Check whether this Task belongs to our Thing
  int thingId = doc["TaskingCapability"]["Thing"]["id"] | -1;
  int capabilityId = doc["TaskingCapability"]["id"] | -1;

  if (thingId != MY_THING_ID) {
    Serial.print("Ignoring task for Thing ID: ");
    Serial.println(thingId);
    return;
  }

  Serial.printf("Task for Thing %d, TaskingCapability %d\n", thingId, capabilityId);

  // Extract tasking parameters
  JsonVariant params = doc["taskingParameters"];
  if (params.isNull()) {
    Serial.println("No taskingParameters found in message.");
    return;
  }

  // 1. Check for "status" (or "state" / "on")
  bool hasPowerCmd = false;
  bool turnOn = false;

  if (params["status"].is<const char*>()) {
    String status = params["status"].as<String>();
    status.toUpperCase();
    turnOn = (status == "ON" || status == "TRUE" || status == "1");
    hasPowerCmd = true;
    Serial.println("Parsed status: " + status);
  } 
  else if (params["state"].is<const char*>()) {
    String state = params["state"].as<String>();
    state.toUpperCase();
    turnOn = (state == "ON" || state == "TRUE" || state == "1");
    hasPowerCmd = true;
    Serial.println("Parsed state: " + state);
  } 
  else if (params["on"].is<bool>()) {
    turnOn = params["on"].as<bool>();
    hasPowerCmd = true;
    Serial.println(turnOn ? "Parsed on: true" : "Parsed on: false");
  }

  // 2. Check for "brightness" (0-100%)
  bool hasBrightness = params["brightness"].is<int>() || params["brightness"].is<float>();
  int brightness = -1;

  if (hasBrightness) {
    brightness = params["brightness"].as<int>();
    if (brightness < 0 || brightness > 100) {
      Serial.println("Invalid brightness value (expected 0-100)");
      return;
    }
    Serial.printf("Parsed brightness: %d%%\n", brightness);
  }

  // 3. Route by TaskingCapability id
  if (capabilityId == STATUS_CAPABILITY_ID) {
    if (!hasPowerCmd) {
      Serial.println("Status task has no status parameter.");
      return;
    }
    digitalWrite(LIGHT_PIN, turnOn ? HIGH : LOW);
    Serial.println(turnOn ? "Status switch ON" : "Status switch OFF");
   // callHomeAssistantLamp(turnOn);
    return;
  }

  if (capabilityId == DIMMER_CAPABILITY_ID) {
    if (!hasPowerCmd && !hasBrightness) {
      Serial.println("Dimmer task has no status or brightness.");
      return;
    }
    // Brightness alone: >0 turns the light ON, 0 turns it OFF
    bool finalPowerState = hasPowerCmd ? turnOn : (brightness > 0);
    digitalWrite(LIGHT_PIN, finalPowerState ? HIGH : LOW);
    Serial.printf("Dimmer %s", finalPowerState ? "ON" : "OFF");
    if (hasBrightness) {
      Serial.printf(", brightness %d%%", brightness);
    }
    Serial.println();
   // callHomeAssistantDimmer(finalPowerState, hasBrightness ? brightness : -1);
    return;
  }

  Serial.printf("Ignoring unknown TaskingCapability ID: %d\n", capabilityId);
}


// --- ESP-IDF MQTT Event Callback ---
static void mqtt_event_handler(void* handler_args, esp_event_base_t base, int32_t event_id, void* event_data) {
  esp_mqtt_event_handle_t event = (esp_mqtt_event_handle_t)event_data;

  switch ((esp_mqtt_event_id_t)event_id) {
    case MQTT_EVENT_CONNECTED:
      Serial.println("Connected to wss://stapi.delathouwer.me/mqtt");
      esp_mqtt_client_subscribe(mqttClient, MQTT_TOPIC, 0);
      Serial.print("Subscribed to: ");
      Serial.println(MQTT_TOPIC);
      digitalWrite(USER_LED, LOW);
      break;

    case MQTT_EVENT_DISCONNECTED:
      Serial.println("MQTT disconnected, will auto-reconnect...");
      digitalWrite(USER_LED, HIGH);
      break;

    case MQTT_EVENT_DATA:
      Serial.printf("Received [%.*s]: %.*s\n", event->topic_len, event->topic, event->data_len, event->data);
      handleTaskPayload(event->data, event->data_len);
      break;

    case MQTT_EVENT_ERROR:
      Serial.println("MQTT_EVENT_ERROR occurred");
      break;

    default:
      break;
  }
}

void startMqtt() {
  esp_mqtt_client_config_t mqtt_cfg = {};
  mqtt_cfg.broker.address.uri = MQTT_URI;

  // Use ESP32's built-in root CA bundle to verify Let's Encrypt / TLS certs
  mqtt_cfg.broker.verification.crt_bundle_attach = esp_crt_bundle_attach;

  // Increase buffer for Mosquitto\s larger JSON payloads
  mqtt_cfg.buffer.size = 2048;
  mqtt_cfg.buffer.out_size = 1024;

  // Optional authentication:
  // mqtt_cfg.credentials.username = MQTT_USER;
  // mqtt_cfg.credentials.authentication.password = MQTT_PASS;

  mqttClient = esp_mqtt_client_init(&mqtt_cfg);
  esp_mqtt_client_register_event(mqttClient, (esp_mqtt_event_id_t)ESP_EVENT_ANY_ID, mqtt_event_handler, nullptr);
  esp_mqtt_client_start(mqttClient);
}

void setup() {
  Serial.begin(115200);
  delay(155);

  pinMode(USER_LED, OUTPUT);
  digitalWrite(USER_LED, HIGH);

  WiFi.begin(SECRET_SSID, SECRET_PASS);
  Serial.print("Connecting to Wi-Fi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nWi-Fi connected!");

  // TLS certificate validation requires accurate system time via NTP
  configTime(0, 0, "pool.ntp.org", "time.nist.gov");
  Serial.print("Syncing NTP time");
  time_t now = time(nullptr);
  while (now < 1700000000) {
    delay(500);
    Serial.print(".");
    now = time(nullptr);
  }
  Serial.println("\nTime synced!");

  startMqtt();
}

void loop() {
  // esp_mqtt_client runs asynchronously in its own FreeRTOS task
  delay(1000);
}
