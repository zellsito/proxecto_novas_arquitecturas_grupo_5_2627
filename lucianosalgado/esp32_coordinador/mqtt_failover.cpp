#include "mqtt_failover.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <PubSubClient.h>
#include <WiFi.h>
#include <math.h>
#include <string.h>

#include "config.h"
#include "hmi_display.h"
#include "wifi_time.h"

namespace {
WiFiClient wifiClient;
PubSubClient mqtt(wifiClient);
CoordState* gState = nullptr;

unsigned long lastConnectAttemptMs = 0;
unsigned long lastPrimaryProbeMs = 0;

const char* shortIp(const char* ip) {
  const char* dot = strrchr(ip, '.');
  return dot ? dot : ip;
}

bool isClearEvent(const String& evt) {
  return evt.indexOf("CLEAR") >= 0 || evt.indexOf("NORMAL") >= 0 || evt.indexOf("RECOVER") >= 0;
}

void setAlertBit(uint8_t bit, bool active) {
  if (!gState) return;
  if (active) {
    gState->activeAlertsMask |= bit;
  } else {
    gState->activeAlertsMask &= ~bit;
  }
}

void handleAlertMessage(const String& subtopic, JsonDocument& doc) {
  String evt = doc["event"] | "";
  evt.toUpperCase();

  bool active = doc["active"].is<bool>() ? doc["active"].as<bool>() : !isClearEvent(evt);

  uint8_t bit = 0;
  const char* label = "ALRT";
  BeepKind beep = BeepKind::WARNING;

  if (subtopic == "fuga") {
    bit = AlertBit::LEAK;
    label = "FUGA";
    beep = BeepKind::CRITICAL;
  } else if (subtopic == "hidrico") {
    bit = AlertBit::WATER;
    label = "AGUA";
  } else if (subtopic == "escotilla") {
    bit = AlertBit::HATCH;
    label = "ESCOT";
    beep = BeepKind::CRITICAL;
  } else if (subtopic == "temperatura") {
    bit = AlertBit::TEMP;
    label = "TEMP";
  } else if (subtopic == "humedad") {
    bit = AlertBit::HUM;
    label = "HUMED";
  } else if (subtopic == "co2") {
    // Evitar doble eco de nuestra propia alerta local
    if (String(doc["device_id"] | "") == DEVICE_ID) return;
    bit = AlertBit::CO2;
    label = "CO2";
    beep = BeepKind::CRITICAL;
  }

  if (bit != 0) setAlertBit(bit, active);

  if (active) {
    char l0[12];
    snprintf(l0, sizeof(l0), "!%s!", label);
    showHmiEvent(l0, "ALERTA", beep);
  } else {
    char l0[12];
    snprintf(l0, sizeof(l0), "OK %s", label);
    showHmiEvent(l0, "NORMAL", BeepKind::INFO);
  }
}

void handleEventMessage(const String& subtopic, JsonDocument& doc) {
  String evt = doc["event"] | doc["action"] | "";
  evt.toUpperCase();

  if (subtopic == "hidrico") {
    bool open = evt.indexOf("OPEN") >= 0;
    gState->valveOpen = open;
    showHmiEvent("EVT VLV", open ? "OPEN" : "CLOSED", BeepKind::INFO);
  } else if (subtopic == "ventilacion") {
    bool on = evt.indexOf("ON") >= 0;
    gState->fanOn = on;
    showHmiEvent("EVT FAN", on ? "ON" : "OFF", BeepKind::INFO);
  } else if (subtopic == "seguridad") {
    bool armed = evt.indexOf("DISARM") < 0;
    showHmiEvent("EVT SEG", armed ? "ARMED" : "DISARM", BeepKind::INFO);
  }
}

void onMqttMessage(char* rawTopic, byte* payload, unsigned int length) {
  if (!gState) return;

  String topic(rawTopic);
  String prefix = String(MQTT_BASE_TOPIC) + "/";
  if (!topic.startsWith(prefix)) return;
  String rel = topic.substring(prefix.length());

  JsonDocument doc;
  if (deserializeJson(doc, payload, length)) return;

  if (rel == "telemetria/ambiente") {
    if (doc["temperature_c"].is<float>()) gState->temperatureC = doc["temperature_c"].as<float>();
    if (doc["humidity_pct"].is<float>()) gState->humidityPct = doc["humidity_pct"].as<float>();
    if (doc["gas_ppm"].is<float>()) gState->remoteGasPpm = doc["gas_ppm"].as<float>();
    if (doc["fan_state"].is<const char*>()) {
      gState->fanOn = String(doc["fan_state"].as<const char*>()).equalsIgnoreCase("ON");
    }
    gState->hasEnv = true;
  } else if (rel == "telemetria/hidrico") {
    if (doc["tank_level_pct"].is<float>()) gState->tankLevelPct = doc["tank_level_pct"].as<float>();
    if (doc["leak_detected"].is<bool>()) gState->leakDetected = doc["leak_detected"].as<bool>();
    if (doc["valve_state"].is<const char*>()) {
      gState->valveOpen = String(doc["valve_state"].as<const char*>()).equalsIgnoreCase("OPEN");
    }
    gState->hasWater = true;
  } else if (rel == "telemetria/acceso") {
    if (doc["hatch_state"].is<const char*>()) {
      gState->hatchOpen = String(doc["hatch_state"].as<const char*>()).equalsIgnoreCase("open");
      gState->hasAccess = true;
    }
  } else if (rel == "estado/actuadores") {
    if (doc["valve_state"].is<const char*>()) {
      gState->valveOpen = String(doc["valve_state"].as<const char*>()).equalsIgnoreCase("OPEN");
    }
    if (doc["fan_state"].is<const char*>()) {
      gState->fanOn = String(doc["fan_state"].as<const char*>()).equalsIgnoreCase("ON");
    }
    String evt = doc["event"] | "";
    if (evt.startsWith("REJECTED")) {
      showHmiEvent("BLOQUEO", "INTERLK", BeepKind::WARNING);
    }
  } else if (rel.startsWith("alerta/")) {
    handleAlertMessage(rel.substring(7), doc);
  } else if (rel.startsWith("evento/")) {
    handleEventMessage(rel.substring(7), doc);
  }
}

bool tryConnectBroker(const char* host, bool isPrimary) {
  if (!host || host[0] == '\0') return false;

  String clientId = String(DEVICE_ID) + "-" + String(static_cast<uint32_t>(ESP.getEfuseMac()), HEX);
  mqtt.setServer(host, MQTT_PORT);

  Serial.print("[MQTT] Intentando ");
  Serial.print(isPrimary ? "PRIMARIO " : "SECUNDARIO ");
  Serial.print(host);
  Serial.print(":");
  Serial.println(MQTT_PORT);

  bool ok = (strlen(MQTT_USER) > 0)
                ? mqtt.connect(clientId.c_str(), MQTT_USER, MQTT_PASS)
                : mqtt.connect(clientId.c_str());

  if (!ok) {
    Serial.print("[MQTT] Falló (rc=");
    Serial.print(mqtt.state());
    Serial.println(")");
    return false;
  }

  gState->mqttConnected = true;
  gState->usingPrimaryBroker = isPrimary;
  gState->activeBroker = host;

  mqtt.subscribe(Config::topic("telemetria/#").c_str(), 0);
  mqtt.subscribe(Config::topic("alerta/#").c_str(), 1);
  mqtt.subscribe(Config::topic("evento/#").c_str(), 1);
  mqtt.subscribe(Config::topic("estado/actuadores").c_str(), 1);

  Serial.print("[MQTT] Conectado a ");
  Serial.println(host);

  char l1[12];
  snprintf(l1, sizeof(l1), "%s OK", shortIp(host));
  showHmiEvent(isPrimary ? "MQTT PRI" : "MQTT SEC", l1, BeepKind::INFO);

  publishCo2Telemetry(*gState);
  return true;
}

bool isPrimaryBrokerReachable() {
  WiFiClient probe;
  bool up = probe.connect(MQTT_HOST_PRIMARY, MQTT_PORT, Config::MQTT_PROBE_TIMEOUT_MS);
  if (up) probe.stop();
  return up;
}
}  // namespace

void initMqttFailover(CoordState& state) {
  gState = &state;
  mqtt.setBufferSize(Config::MQTT_BUFFER_SIZE);
  mqtt.setKeepAlive(Config::MQTT_KEEPALIVE_SEC);
  mqtt.setSocketTimeout(Config::MQTT_SOCKET_TIMEOUT_SEC);
  mqtt.setCallback(onMqttMessage);
}

void loopMqttFailover(CoordState& state) {
  state.wifiConnected = isWiFiConnected();
  if (!state.wifiConnected) {
    state.mqttConnected = false;
    return;
  }

  unsigned long now = millis();

  if (mqtt.connected()) {
    state.mqttConnected = true;
    mqtt.loop();

    // Failback automático: si estamos en secundario, verificar si volvió el primario
    if (!state.usingPrimaryBroker && (now - lastPrimaryProbeMs >= Config::MQTT_FAILBACK_CHECK_MS)) {
      lastPrimaryProbeMs = now;
      if (isPrimaryBrokerReachable()) {
        Serial.println("[MQTT] Primario recuperado -> cambiando a primario...");
        mqtt.disconnect();
        state.mqttConnected = false;
        lastConnectAttemptMs = 0;  // Reconectar de inmediato en el próximo ciclo
      }
    }
    return;
  }

  state.mqttConnected = false;
  if (lastConnectAttemptMs != 0 && (now - lastConnectAttemptMs < Config::MQTT_RETRY_MS)) {
    return;
  }
  lastConnectAttemptMs = now;

  // Primero intenta primario (192.168.1.130); si falla, cae al secundario (192.168.1.132)
  if (!tryConnectBroker(MQTT_HOST_PRIMARY, true)) {
    if (strcmp(MQTT_HOST_PRIMARY, MQTT_HOST_SECONDARY) != 0) {
      if (tryConnectBroker(MQTT_HOST_SECONDARY, false)) {
        lastPrimaryProbeMs = now;
      }
    }
  }
}

void publishCo2Telemetry(const CoordState& state) {
  JsonDocument doc;
  doc["device_id"] = DEVICE_ID;
  doc["co2_ppm"] = roundf(state.localCo2Ppm);
  doc["mq135_raw"] = state.mq135Raw;
  doc["alert_active"] = state.localCo2Alert;
  doc["simulated"] = false;
  doc["timestamp"] = getIsoTimestamp();

  String t = Config::topic("telemetria/co2");
  String payload;
  serializeJson(doc, payload);

  Serial.print("[TX] ");
  Serial.print(t);
  Serial.print(": ");
  Serial.println(payload);

  if (mqtt.connected()) {
    mqtt.publish(t.c_str(), payload.c_str(), false);
  }
}

void publishCo2Alert(const CoordState& state) {
  JsonDocument doc;
  doc["device_id"] = DEVICE_ID;
  doc["severity"] = state.localCo2Alert ? "CRITICAL" : "INFO";
  doc["event"] = state.localCo2Alert ? "HIGH_CO2" : "CO2_NORMAL";
  doc["alert_id"] = "co2";
  doc["text"] = state.localCo2Alert ? "CO2 elevado en superficie (>= 1000 ppm)"
                                    : "CO2 normalizado en superficie";
  doc["active"] = state.localCo2Alert;
  doc["value"] = roundf(state.localCo2Ppm);
  doc["timestamp"] = getIsoTimestamp();

  String t = Config::topic("alerta/co2");
  String payload;
  serializeJson(doc, payload);

  Serial.print("[TX] ");
  Serial.print(t);
  Serial.print(": ");
  Serial.println(payload);

  if (mqtt.connected()) {
    mqtt.publish(t.c_str(), payload.c_str(), true);
  }
}
