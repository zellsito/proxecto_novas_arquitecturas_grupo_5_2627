#include "wifi_time.h"

#include <WiFi.h>
#include <time.h>

#include "config.h"

namespace {
unsigned long lastWiFiAttemptMs = 0;
bool wasConnected = false;
}  // namespace

void initWifiAndTime() {
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  configTime(0, 0, "pool.ntp.org", "time.nist.gov");
}

bool isWiFiConnected() {
  return WiFi.status() == WL_CONNECTED;
}

bool ensureWiFi() {
  if (isWiFiConnected()) {
    if (!wasConnected) {
      wasConnected = true;
      Serial.print("[WIFI] Conectado. IP: ");
      Serial.println(WiFi.localIP());
    }
    return true;
  }

  wasConnected = false;
  unsigned long now = millis();
  if (lastWiFiAttemptMs != 0 && (now - lastWiFiAttemptMs < Config::WIFI_RETRY_MS)) {
    return false;
  }
  lastWiFiAttemptMs = now;

  Serial.print("[WIFI] Conectando a ");
  Serial.println(WIFI_SSID);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  return false;
}

String getIsoTimestamp() {
  struct tm timeinfo;
  if (getLocalTime(&timeinfo, 10)) {
    char buf[25];
    strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &timeinfo);
    return String(buf);
  }
  return "1970-01-01T00:00:00Z";
}
