#pragma once

#include "coord_state.h"

void initMq135();

// Lee el MQ-135, actualiza state.mq135Raw / localCo2Ppm y devuelve true
// si cambió el estado de alerta local de CO2 (con histéresis).
bool readMq135(CoordState& state);
