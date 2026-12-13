#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include "secrets.h"

// Fail-over MQTT: Fog (preferido) -> Cloudlet (respaldo) -> Fog (fail-back).
// En una misma red Wi-Fi; NO cambia de SSID, cambia el servidor MQTT.
WiFiClient bunkerTransport;
PubSubClient mqtt(bunkerTransport);

enum class ServidorMQTT { FOG, CLOUDLET };
class FailoverMQTT {
public:
    void begin(void (*onConnect)()) {
        callbackConectado = onConnect;
        mqtt.setBufferSize(768);
        mqtt.setKeepAlive(8);       // deteccion de enlace MQTT muerto (aproximada)
        mqtt.setSocketTimeout(3);  // limite de espera MQTT (segundos)
        WiFi.mode(WIFI_STA);
        WiFi.begin(WIFI_SSID, WIFI_PASS);
        ultimaWifi = millis();
        Serial.println("[WIFI] Conectando...");
    }

    void loop() {
        const unsigned long now = millis();
        if (WiFi.status() != WL_CONNECTED) {
            if (wifiEstabaConectada) {
                Serial.println("[WIFI] Conexion perdida");
                wifiEstabaConectada = false;
                mqtt.disconnect();
                bunkerTransport.stop();
                siguiente = ServidorMQTT::FOG;
            }
            if (now - ultimaWifi >= 10000UL) {
                ultimaWifi = now;
                Serial.println("[WIFI] Reintentando...");
                WiFi.disconnect();
                WiFi.begin(WIFI_SSID, WIFI_PASS);
            }
            return;
        }
        if (!wifiEstabaConectada) {
            wifiEstabaConectada = true;
            Serial.print("[WIFI] Conectado. IP: ");
            Serial.println(WiFi.localIP());
            ultimoIntento = 0;
            siguiente = ServidorMQTT::FOG;
        }

        if (mqtt.connected()) {
            // mqtt.loop() procesa PINGRESP y avisara al perder la sesion.
            if (!mqtt.loop()) {
                Serial.println("[MQTT] Sesion interrumpida");
                mqtt.disconnect();
                bunkerTransport.stop();
                siguiente = (activo == ServidorMQTT::FOG)
                           ? ServidorMQTT::CLOUDLET : ServidorMQTT::FOG;
                ultimoIntento = millis();
                return;
            }
            // Si estamos en Cloudlet, comprobar si el Fog volvio (30 s).
            if (activo == ServidorMQTT::CLOUDLET &&
                now - ultimaPruebaFog >= 30000UL) {
                ultimaPruebaFog = now;
                WiFiClient prueba;
                IPAddress ip;
                bool alcanzable = ip.fromString(MQTT_FOG_HOST) &&
                                  prueba.connect(ip, MQTT_FOG_PORT, 1200);
                prueba.stop();
                if (alcanzable) {
                    Serial.println("[FAILBACK] Fog accesible: intentando volver");
                    mqtt.disconnect();
                    bunkerTransport.stop();
                    siguiente = ServidorMQTT::FOG;
                    ultimoIntento = 0;
                }
            }
            return;
        }

        if (ultimoIntento != 0 && now - ultimoIntento < 4000UL) return;
        ultimoIntento = now;
        const bool fog = siguiente == ServidorMQTT::FOG;
        const char* host = fog ? MQTT_FOG_HOST : MQTT_CLOUD_HOST;
        const uint16_t port = fog ? MQTT_FOG_PORT : MQTT_CLOUD_PORT;
        mqtt.setServer(host, port);
        Serial.printf("[MQTT] Intentando %s %s:%u ...\n", fog ? "FOG" : "CLOUDLET", host, port);

        String id = String(DEVICE_ID) + "-" + String((uint32_t)ESP.getEfuseMac(), HEX);
        bool ok = strlen(MQTT_USER) ? mqtt.connect(id.c_str(), MQTT_USER, MQTT_PASS)
                                    : mqtt.connect(id.c_str());
        if (ok) {
            activo = siguiente;
            Serial.printf("[MQTT] CONECTADO a %s\n", fog ? "FOG" : "CLOUDLET");
            if (callbackConectado) callbackConectado();
            // Programamos la prueba de retorno solo tras usar respaldo.
            if (!fog) ultimaPruebaFog = millis();
        } else {
            Serial.printf("[MQTT] %s fallo, rc=%d\n", fog ? "FOG" : "CLOUDLET", mqtt.state());
            bunkerTransport.stop();
            siguiente = fog ? ServidorMQTT::CLOUDLET : ServidorMQTT::FOG;
        }
    }

    bool esFog() const { return mqtt.connected() && activo == ServidorMQTT::FOG; }
    const char* nombreActivo() const {
        if (!mqtt.connected()) return "SIN_CONEXION";
        return activo == ServidorMQTT::FOG ? "FOG" : "CLOUDLET";
    }

private:
    void (*callbackConectado)() = nullptr;
    ServidorMQTT siguiente = ServidorMQTT::FOG;
    ServidorMQTT activo = ServidorMQTT::FOG;
    unsigned long ultimaWifi = 0;
    unsigned long ultimoIntento = 0;
    unsigned long ultimaPruebaFog = 0;
    bool wifiEstabaConectada = false;
};
FailoverMQTT failover;
