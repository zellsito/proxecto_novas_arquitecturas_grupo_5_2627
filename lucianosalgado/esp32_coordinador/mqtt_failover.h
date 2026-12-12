#pragma once

#include "coord_state.h"

void initMqttFailover(CoordState& state);
void loopMqttFailover(CoordState& state);
void publishCo2Telemetry(const CoordState& state);
void publishCo2Alert(const CoordState& state);
