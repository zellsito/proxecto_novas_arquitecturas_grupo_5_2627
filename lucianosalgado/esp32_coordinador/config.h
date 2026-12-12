#pragma once

#include <Arduino.h>
#include "secrets.h"

namespace Config {
// Comunicación y tiempos
constexpr unsigned long SERIAL_BAUD = 115200;
constexpr unsigned long WIFI_RETRY_MS = 5000;
constexpr unsigned long MQTT_RETRY_MS = 2000;
constexpr unsigned long MQTT_FAILBACK_CHECK_MS = 5000;
constexpr uint16_t MQTT_PROBE_TIMEOUT_MS = 250;
constexpr uint16_t MQTT_KEEPALIVE_SEC = 5;
constexpr uint16_t MQTT_SOCKET_TIMEOUT_SEC = 2;
constexpr uint16_t MQTT_BUFFER_SIZE = 512;
constexpr unsigned long CO2_PUBLISH_INTERVAL_MS = 5000;

// LCD 0802A (8x2, modo paralelo 4 bits - FireBeetle 2 ESP32-S3)
constexpr uint8_t LCD_COLS = 8;
constexpr uint8_t LCD_ROWS = 2;
constexpr int LCD_RS_PIN = 38;  // D3
constexpr int LCD_E_PIN = 18;   // D6
constexpr int LCD_D4_PIN = 4;   // A0
constexpr int LCD_D5_PIN = 5;   // A1
constexpr int LCD_D6_PIN = 6;   // A2
constexpr int LCD_D7_PIN = 7;   // D5
constexpr unsigned long LCD_PAGE_MS = 3000;
constexpr unsigned long LCD_EVENT_MS = 3500;

// Buzzer pasivo (MO = GPIO 15)
constexpr int BUZZER_PIN = 15;

// Sensor CO2 / Calidad de aire Keyestudio MQ-135 (A4 = GPIO 10)
constexpr int MQ135_ADC_PIN = 10;
constexpr uint8_t MQ135_SAMPLES = 8;
constexpr int MQ135_CLEAN_RAW = 450;     // Referencia aprox. aire limpio (~400 ppm)
constexpr int MQ135_MAX_RAW = 3200;      // Referencia aprox. aire muy cargado (~2500 ppm)
constexpr float CO2_ALERT_ON_PPM = 1000.0f;
constexpr float CO2_ALERT_OFF_PPM = 850.0f;

// Tópicos MQTT (bajo MQTT_BASE_TOPIC)
inline String topic(const char* suffix) {
  return String(MQTT_BASE_TOPIC) + "/" + suffix;
}
}  // namespace Config
