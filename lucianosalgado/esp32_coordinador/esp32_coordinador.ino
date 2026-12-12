#include <Arduino.h>

#include "config.h"
#include "coord_state.h"
#include "hmi_display.h"
#include "mq135_sensor.h"
#include "mqtt_failover.h"
#include "wifi_time.h"

namespace {
CoordState state;
unsigned long lastCo2PublishMs = 0;
}  // namespace

void setup() {
  Serial.begin(Config::SERIAL_BAUD);
  delay(800);
  Serial.println("\nBunkerOS - ESP32 Coordinador (LCD 0802A + Buzzer + MQ-135 + MQTT Failover)");

  initHmi();
  initMq135();
  initWifiAndTime();
  initMqttFailover(state);

  ensureWiFi();
  readMq135(state);
}

void loop() {
  ensureWiFi();
  loopMqttFailover(state);
  loopHmi(state);

  unsigned long now = millis();
  if (now - lastCo2PublishMs >= Config::CO2_PUBLISH_INTERVAL_MS) {
    lastCo2PublishMs = now;

    if (readMq135(state)) {
      if (state.localCo2Alert) {
        char l1[12];
        snprintf(l1, sizeof(l1), "%d ppm", static_cast<int>(state.localCo2Ppm));
        showHmiEvent("!CO2!", l1, BeepKind::CRITICAL);
      } else {
        showHmiEvent("OK CO2", "NORMAL", BeepKind::INFO);
      }
      publishCo2Alert(state);
    }

    publishCo2Telemetry(state);
  }
}
