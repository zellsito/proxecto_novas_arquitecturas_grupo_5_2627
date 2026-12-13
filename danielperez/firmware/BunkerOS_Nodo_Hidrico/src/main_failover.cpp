#include <Arduino.h>
#include <ArduinoJson.h>
#include <ESP32Servo.h>
#include <math.h>
#include "FailoverMQTT.h"

constexpr uint8_t PIN_TRIG = 26, PIN_ECHO = 25, PIN_FUGA = 34, PIN_SERVO = 18;
// CALIBRAR en el montaje real
constexpr float DISTANCIA_VACIO_CM = 25.0f;
constexpr float DISTANCIA_LLENO_CM = 5.0f;
constexpr int UMBRAL_FUGA_ON = 1200, UMBRAL_FUGA_OFF = 800;
constexpr int ANGULO_CERRADO = 0, ANGULO_ABIERTO = 90;
constexpr unsigned long TELEMETRY_MS = 5000;
constexpr unsigned long FUGA_MS = 250; // Proteccion local rapida

Servo servoValvula;
float distanciaCm = NAN, nivelPorcentaje = NAN;
int lecturaAgua = 0;
bool fugaDetectada = false, valvulaAbierta = false;
String modoValvula = "AUTO";
unsigned long ultimaTelemetria = 0, ultimaFuga = 0;

String topicHidrico() { return String(MQTT_BASE_TOPIC) + "/telemetria/hidrico"; }
String topicActuadores() { return String(MQTT_BASE_TOPIC) + "/estado/actuadores"; }
String topicEstadoFisico() { return String(MQTT_BASE_TOPIC) + "/estado/nodo_hidrico"; }

void moverValvula(bool abrir) {
    if (abrir && fugaDetectada) {
        Serial.println("[SEGURIDAD] Apertura bloqueada por fuga");
        return;
    }
    if (valvulaAbierta == abrir) return;
    servoValvula.write(abrir ? ANGULO_ABIERTO : ANGULO_CERRADO);
    valvulaAbierta = abrir;
    Serial.printf("[SERVO] Orden: %s\n", abrir ? "OPEN" : "CLOSED");
}
void publicarEstadoFisico() {
    if (!mqtt.connected()) return;
    JsonDocument doc;
    doc["device_id"] = DEVICE_ID;
    doc["valve_state"] = valvulaAbierta ? "OPEN" : "CLOSED";
    doc["valve_mode"] = modoValvula;
    doc["leak_detected"] = fugaDetectada;
    doc["simulated"] = false;
    String payload; serializeJson(doc, payload);
    bool ok = mqtt.publish(topicEstadoFisico().c_str(), payload.c_str(), true);
    Serial.printf("[TX ESTADO %s] %s\n", ok ? "OK" : "ERROR", payload.c_str());
}
void leerFuga() {
    uint32_t suma = 0;
    for (int i = 0; i < 8; ++i) { suma += analogRead(PIN_FUGA); delay(2); }
    lecturaAgua = suma / 8;
    bool anterior = fugaDetectada;
    if (!fugaDetectada && lecturaAgua >= UMBRAL_FUGA_ON) fugaDetectada = true;
    else if (fugaDetectada && lecturaAgua <= UMBRAL_FUGA_OFF) fugaDetectada = false;
    // La deteccion y el cierre local no necesitan MQTT.
    if (fugaDetectada) moverValvula(false);
    if (anterior != fugaDetectada) {
        Serial.printf("[FUGA] CAMBIO -> %s (ADC=%d)\n", fugaDetectada ? "FUGA" : "SECO", lecturaAgua);
        publicarEstadoFisico();
    }
}
void leerUltrasonico() {
    digitalWrite(PIN_TRIG, LOW); delayMicroseconds(2);
    digitalWrite(PIN_TRIG, HIGH); delayMicroseconds(10);
    digitalWrite(PIN_TRIG, LOW);
    unsigned long duracion = pulseIn(PIN_ECHO, HIGH, 30000UL);
    if (!duracion) {
        distanciaCm = nivelPorcentaje = NAN;
        Serial.println("[HC-SR04] Sin eco valido");
        return;
    }
    distanciaCm = duracion * 0.0343f / 2.0f;
    if (distanciaCm < 2.0f || distanciaCm > 400.0f) {
        distanciaCm = nivelPorcentaje = NAN;
        Serial.println("[HC-SR04] Fuera de rango");
        return;
    }
    nivelPorcentaje = constrain(
        (DISTANCIA_VACIO_CM - distanciaCm) * 100.0f /
        (DISTANCIA_VACIO_CM - DISTANCIA_LLENO_CM), 0.0f, 100.0f);
    Serial.printf("[NIVEL] Distancia: %.1f cm | Nivel: %.1f %%\n", distanciaCm, nivelPorcentaje);
}
void publicarHidrico() {
    if (!mqtt.connected()) return;
    JsonDocument doc;
    doc["device_id"] = DEVICE_ID;
    if (isnan(nivelPorcentaje)) doc["tank_level_pct"] = nullptr;
    else doc["tank_level_pct"] = roundf(nivelPorcentaje * 10) / 10;
    if (isnan(distanciaCm)) doc["distance_cm"] = nullptr;
    else doc["distance_cm"] = roundf(distanciaCm * 10) / 10;
    doc["leak_detected"] = fugaDetectada;
    doc["valve_state"] = valvulaAbierta ? "OPEN" : "CLOSED";
    doc["simulated"] = false;
    String payload; serializeJson(doc, payload);
    bool ok = mqtt.publish(topicHidrico().c_str(), payload.c_str());
    Serial.printf("[TX HIDRICO %s] %s\n", ok ? "OK" : "ERROR", payload.c_str());
}
void recibirMQTT(char* topic, byte* payload, unsigned int length) {
    if (String(topic) != topicActuadores()) return;
    JsonDocument doc;
    if (deserializeJson(doc, payload, length)) { Serial.println("[MQTT] Estado invalido"); return; }
    const char* modo = doc["valve_mode"] | "";
    const char* estado = doc["valve_state"] | "";
    if (!strcmp(modo, "AUTO")) modoValvula = "AUTO";
    else if (!strcmp(modo, "MANUAL")) modoValvula = "MANUAL";
    if (!strcmp(estado, "OPEN")) moverValvula(true);
    else if (!strcmp(estado, "CLOSED")) moverValvula(false);
    Serial.printf("[RX ACTUADORES] valve_mode=%s valve_state=%s\n", modo, estado);
    publicarEstadoFisico();
}
void conectadoAlBroker() {
    mqtt.subscribe(topicActuadores().c_str(), 1);
    publicarEstadoFisico();
    publicarHidrico();
}
void setup() {
    Serial.begin(115200); delay(500);
    pinMode(PIN_TRIG, OUTPUT); pinMode(PIN_ECHO, INPUT);
    digitalWrite(PIN_TRIG, LOW);
    pinMode(PIN_FUGA, INPUT); analogReadResolution(12);
    servoValvula.setPeriodHertz(50);
    servoValvula.attach(PIN_SERVO, 500, 2400);
    servoValvula.write(ANGULO_CERRADO); // seguro al arrancar (verificar mecanica)
    valvulaAbierta = false;
    leerFuga(); leerUltrasonico();
    mqtt.setCallback(recibirMQTT);
    Serial.println("=== BunkerOS HIDRICO: FOG -> CLOUDLET ===");
    failover.begin(conectadoAlBroker);
}
void loop() {
    // Prioridad al cierre por fuga, incluso si MQTT no funciona.
    if (ultimaFuga == 0 || millis() - ultimaFuga >= FUGA_MS) {
        ultimaFuga = millis();
        leerFuga();
    }
    if (ultimaTelemetria == 0 || millis() - ultimaTelemetria >= TELEMETRY_MS) {
        ultimaTelemetria = millis();
        leerUltrasonico();
        Serial.printf("[FUGA] ADC=%d, estado=%s\n", lecturaAgua, fugaDetectada ? "FUGA" : "SECO");
        publicarHidrico();
    }
    failover.loop();
    delay(10);
}
