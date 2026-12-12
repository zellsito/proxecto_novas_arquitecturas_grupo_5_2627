#pragma once

#include <Arduino.h>

void initWifiAndTime();
bool ensureWiFi();
bool isWiFiConnected();
String getIsoTimestamp();
