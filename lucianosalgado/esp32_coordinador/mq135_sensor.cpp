#include "mq135_sensor.h"

#include <Arduino.h>

#include "config.h"

void initMq135() {
  analogReadResolution(12);
  analogSetPinAttenuation(Config::MQ135_ADC_PIN, ADC_11db);
  pinMode(Config::MQ135_ADC_PIN, INPUT);
}

bool readMq135(CoordState& state) {
  long sum = 0;
  for (uint8_t i = 0; i < Config::MQ135_SAMPLES; i++) {
    sum += analogRead(Config::MQ135_ADC_PIN);
  }
  int raw = static_cast<int>(sum / Config::MQ135_SAMPLES);
  state.mq135Raw = raw;

  // Mapeo lineal aproximado (400 ppm aire limpio -> 2500 ppm aire muy cargado)
  float ratio = static_cast<float>(raw - Config::MQ135_CLEAN_RAW) /
                static_cast<float>(Config::MQ135_MAX_RAW - Config::MQ135_CLEAN_RAW);
  if (ratio < 0.0f) ratio = 0.0f;
  if (ratio > 1.5f) ratio = 1.5f;
  state.localCo2Ppm = 400.0f + ratio * 2100.0f;

  bool prevAlert = state.localCo2Alert;
  if (!state.localCo2Alert && state.localCo2Ppm >= Config::CO2_ALERT_ON_PPM) {
    state.localCo2Alert = true;
  } else if (state.localCo2Alert && state.localCo2Ppm <= Config::CO2_ALERT_OFF_PPM) {
    state.localCo2Alert = false;
  }

  if (state.localCo2Alert) {
    state.activeAlertsMask |= AlertBit::CO2;
  } else {
    state.activeAlertsMask &= ~AlertBit::CO2;
  }

  return state.localCo2Alert != prevAlert;
}
