#pragma once

#include <Arduino.h>
#include "coord_state.h"

enum class BeepKind : uint8_t {
  NONE,
  INFO,     // 1 pitido corto (evento / reconexión)
  WARNING,  // 2 pitidos medios (alerta ambiental)
  CRITICAL  // 3 pitidos agudos rápidos (fuga / escotilla / CO2 alto)
};

void initHmi();
void showHmiEvent(const char* line0, const char* line1, BeepKind beep = BeepKind::INFO);
void loopHmi(const CoordState& state);
