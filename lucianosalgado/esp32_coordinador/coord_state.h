#pragma once

#include <Arduino.h>

struct CoordState {
  // Telemetría ambiental (desde esp32-water-01 / SCD30)
  bool hasEnv = false;
  float temperatureC = 0.0f;
  float humidityPct = 0.0f;
  float remoteGasPpm = 0.0f;
  bool fanOn = false;

  // Telemetría hídrica
  bool hasWater = false;
  float tankLevelPct = 0.0f;
  bool leakDetected = false;
  bool valveOpen = true;

  // Telemetría de acceso
  bool hasAccess = false;
  bool hatchOpen = false;

  // Sensor local MQ-135 (CO2 / calidad de aire)
  int mq135Raw = 0;
  float localCo2Ppm = 400.0f;
  bool localCo2Alert = false;

  // Estado de red y broker MQTT activo
  bool wifiConnected = false;
  bool mqttConnected = false;
  bool usingPrimaryBroker = true;
  const char* activeBroker = "";

  // Alertas activas (bitmask liviano para LCD y buzzer)
  // bit 0: fuga, 1: hidrico, 2: escotilla, 3: temp, 4: hum, 5: co2
  uint8_t activeAlertsMask = 0;

  uint8_t activeAlertCount() const {
    uint8_t count = 0;
    for (uint8_t i = 0; i < 6; i++) {
      if (activeAlertsMask & (1u << i)) count++;
    }
    return count;
  }
};

namespace AlertBit {
constexpr uint8_t LEAK = 1u << 0;
constexpr uint8_t WATER = 1u << 1;
constexpr uint8_t HATCH = 1u << 2;
constexpr uint8_t TEMP = 1u << 3;
constexpr uint8_t HUM = 1u << 4;
constexpr uint8_t CO2 = 1u << 5;
}  // namespace AlertBit
