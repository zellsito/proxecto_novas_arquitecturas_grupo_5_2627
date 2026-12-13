#include <Arduino.h>
#include <DHT.h>
#include <ArduinoJson.h>
#include "FailoverMQTT.h"

constexpr uint8_t DHT_PIN = 4;
constexpr uint8_t REED_PIN = 5;
constexpr uint8_t RELAY_PIN = 18;
constexpr bool RELAY_ACTIVE_LOW = true;
constexpr bool REED_OPEN_WHEN_HIGH = true;
constexpr unsigned long TELEMETRY_MS = 5000;
constexpr unsigned long REED_DEBOUNCE_MS = 50;
constexpr float TEMP_FAN_ON = 25.0f;
constexpr float TEMP_FAN_OFF = 23.0f;

DHT dht(DHT_PIN, DHT11);
float temperatura = NAN, humedad = NAN;
bool escotillaAbierta = false, ventiladorEncendido = false, modoAutomatico = true;
int lecturaReedAnterior = HIGH, lecturaReedEstable = HIGH;
unsigned long ultimoCambioReed = 0, ultimaTelemetria = 0;

String topicAmbiente() { return String(MQTT_BASE_TOPIC) + "/telemetria/ambiente"; }
String topicAcceso() { return String(MQTT_BASE_TOPIC) + "/telemetria/acceso"; }
String topicActuadores() { return String(MQTT_BASE_TOPIC) + "/estado/actuadores"; }

void controlarRele(bool encender) {
    if (ventiladorEncendido == encender) return;
    digitalWrite(RELAY_PIN, encender ? (RELAY_ACTIVE_LOW ? LOW : HIGH)
                                      : (RELAY_ACTIVE_LOW ? HIGH : LOW));
    ventiladorEncendido = encender;
    Serial.printf("[RELE] Extractor: %s\n", encender ? "ON" : "OFF");
}
void controlAutomatico() {
    if (isnan(temperatura)) return;
    if (temperatura >= TEMP_FAN_ON) controlarRele(true); // seguridad local
    else if (modoAutomatico && temperatura <= TEMP_FAN_OFF) controlarRele(false);
}
void publicarAmbiente() {
    if (!mqtt.connected() || isnan(temperatura) || isnan(humedad)) return;
    JsonDocument doc;
    doc["device_id"] = DEVICE_ID;
    doc["temperature_c"] = temperatura;
    doc["humidity_pct"] = humedad;
    doc["fan_state"] = ventiladorEncendido ? "ON" : "OFF";
    doc["simulated"] = false;
    String payload; serializeJson(doc, payload);
    bool ok = mqtt.publish(topicAmbiente().c_str(), payload.c_str());
    Serial.printf("[TX AMBIENTE %s] %s\n", ok ? "OK" : "ERROR", payload.c_str());
}
void publicarAcceso() {
    if (!mqtt.connected()) return;
    JsonDocument doc;
    doc["device_id"] = DEVICE_ID;
    doc["hatch_state"] = escotillaAbierta ? "open" : "closed";
    doc["simulated"] = false;
    String payload; serializeJson(doc, payload);
    bool ok = mqtt.publish(topicAcceso().c_str(), payload.c_str(), true);
    Serial.printf("[TX ACCESO %s] %s\n", ok ? "OK" : "ERROR", payload.c_str());
}
void recibirMQTT(char* topic, byte* payload, unsigned int length) {
    if (String(topic) != topicActuadores()) return;
    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, payload, length);
    if (err) { Serial.println("[MQTT] Estado invalido"); return; }
    const char* modo = doc["fan_mode"] | "";
    const char* estado = doc["fan_state"] | "";
    if (!strcmp(modo, "AUTO")) modoAutomatico = true;
    else if (!strcmp(modo, "MANUAL")) modoAutomatico = false;
    if (!strcmp(estado, "ON")) controlarRele(true);
    else if (!strcmp(estado, "OFF")) controlarRele(false);
    controlAutomatico();
    Serial.printf("[RX ACTUADORES] fan_mode=%s fan_state=%s\n", modo, estado);
}
void conectadoAlBroker() {
    mqtt.subscribe(topicActuadores().c_str(), 1);
    publicarAcceso();
    publicarAmbiente();
}
void leerReed() {
    int lectura = digitalRead(REED_PIN);
    if (lectura != lecturaReedAnterior) {
        ultimoCambioReed = millis();
        lecturaReedAnterior = lectura;
    }
    if (millis() - ultimoCambioReed < REED_DEBOUNCE_MS) return;
    if (lectura == lecturaReedEstable) return;
    lecturaReedEstable = lectura;
    escotillaAbierta = REED_OPEN_WHEN_HIGH ? lectura == HIGH : lectura == LOW;
    Serial.printf("[REED] Escotilla: %s\n", escotillaAbierta ? "ABIERTA" : "CERRADA");
    publicarAcceso();
}
void leerDHT() {
    float t = dht.readTemperature(), h = dht.readHumidity();
    if (isnan(t) || isnan(h)) { Serial.println("[DHT] Error de lectura"); return; }
    temperatura = t; humedad = h;
    Serial.printf("[DHT] Temperatura: %.1f C | Humedad: %.1f %%\n", temperatura, humedad);
    controlAutomatico();
}
void setup() {
    Serial.begin(115200);
    delay(500);
    digitalWrite(RELAY_PIN, RELAY_ACTIVE_LOW ? HIGH : LOW);
    pinMode(RELAY_PIN, OUTPUT);
    pinMode(REED_PIN, INPUT_PULLUP);
    lecturaReedAnterior = lecturaReedEstable = digitalRead(REED_PIN);
    escotillaAbierta = REED_OPEN_WHEN_HIGH ? lecturaReedEstable == HIGH : lecturaReedEstable == LOW;
    dht.begin();
    mqtt.setCallback(recibirMQTT);
    Serial.println("=== BunkerOS AMBIENTE: FOG -> CLOUDLET ===");
    failover.begin(conectadoAlBroker);
}
void loop() {
    // La proteccion termica y el reed se ejecutan sin depender del broker.
    leerReed();
    if (ultimaTelemetria == 0 || millis() - ultimaTelemetria >= TELEMETRY_MS) {
        ultimaTelemetria = millis();
        leerDHT();
        publicarAmbiente();
    }
    failover.loop();
    delay(10);
}
