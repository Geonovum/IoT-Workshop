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
#include "mqtt_client.h"
#include "esp_crt_bundle.h"
#include "../arduino_secrets.h"

const char* MQTT_URI      = "wss://stapi.delathouwer.me/mqtt";
const char* MQTT_TOPIC    = "v2.0/Tasks";

// Optional: uncomment if you add password auth to mosquitto.conf
// const char* MQTT_USER  = "esp32";
// const char* MQTT_PASS  = "your_password";

// Adjust to match your ESP32-C3 board's LED or relay pin (GPIO 8 is onboard LED on many C3 SuperMini boards)
const int LIGHT_PIN       = 8;

esp_mqtt_client_handle_t mqttClient = nullptr;

// --- Handle Incoming SensorThings v2.0 Task JSON ---
void handleTaskPayload(const char* payload, int len) {
  JsonDocument doc;
  DeserializationError error = deserializeJson(doc, payload, len);

  if (error) {
    Serial.print("JSON parse failed: ");
    Serial.println(error.c_str());
    return;
  }

  // FROST-Server Task JSON typically looks like:
  // { "@iot.id": 1, "taskingParameters": { "light": "ON" } } (or boolean true/false)
  JsonVariant params = doc["taskingParameters"];
  if (params.isNull()) {
    Serial.println("No taskingParameters found in message.");
    return;
  }

  // Check common parameter keys ("state", "light", or "on")
  if (params["state"].is<const char*>()) {
    String state = params["state"].as<String>();
    state.toUpperCase();
    digitalWrite(LIGHT_PIN, (state == "ON" || state == "TRUE" || state == "1") ? HIGH : LOW);
    Serial.println("Light set via string state: " + state);
  } 
  else if (params["on"].is<bool>()) {
    bool isOn = params["on"].as<bool>();
    digitalWrite(LIGHT_PIN, isOn ? HIGH : LOW);
    Serial.println(isOn ? "Light turned ON" : "Light turned OFF");
  }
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
      break;

    case MQTT_EVENT_DISCONNECTED:
      Serial.println("MQTT disconnected, will auto-reconnect...");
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
  
  pinMode(LIGHT_PIN, OUTPUT);
  digitalWrite(LIGHT_PIN, LOW);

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
