#include "hmi_display.h"

#include <LiquidCrystal.h>
#include <stdio.h>
#include <string.h>

#include "config.h"

namespace {
LiquidCrystal lcd(Config::LCD_RS_PIN, Config::LCD_E_PIN,
                  Config::LCD_D4_PIN, Config::LCD_D5_PIN,
                  Config::LCD_D6_PIN, Config::LCD_D7_PIN);

constexpr uint8_t NUM_PAGES = 5;

// Estado de pantalla
char lastLine0[9] = "";
char lastLine1[9] = "";
char eventLine0[9] = "";
char eventLine1[9] = "";
unsigned long eventUntilMs = 0;
unsigned long lastPageSwitchMs = 0;
unsigned long lastRenderMs = 0;
uint8_t currentPage = 0;

// Estado de buzzer no bloqueante
uint8_t beepRemaining = 0;
uint16_t beepFreqHz = 2000;
unsigned long beepStepMs = 120;
unsigned long beepNextToggleMs = 0;
bool beepToneOn = false;

void pad8(char* dst, const char* src) {
  size_t len = strlen(src);
  if (len > 8) len = 8;
  memcpy(dst, src, len);
  for (size_t i = len; i < 8; i++) dst[i] = ' ';
  dst[8] = '\0';
}

void writeLines(const char* raw0, const char* raw1) {
  char l0[9], l1[9];
  pad8(l0, raw0);
  pad8(l1, raw1);

  if (strcmp(l0, lastLine0) != 0) {
    lcd.setCursor(0, 0);
    lcd.print(l0);
    strcpy(lastLine0, l0);
  }
  if (strcmp(l1, lastLine1) != 0) {
    lcd.setCursor(0, 1);
    lcd.print(l1);
    strcpy(lastLine1, l1);
  }
}

void startBeep(BeepKind kind) {
  if (kind == BeepKind::NONE) return;
  if (kind == BeepKind::INFO) {
    beepRemaining = 1;
    beepFreqHz = 1800;
    beepStepMs = 90;
  } else if (kind == BeepKind::WARNING) {
    beepRemaining = 2;
    beepFreqHz = 2200;
    beepStepMs = 140;
  } else {
    beepRemaining = 3;
    beepFreqHz = 2800;
    beepStepMs = 110;
  }
  tone(Config::BUZZER_PIN, beepFreqHz);
  beepToneOn = true;
  beepNextToggleMs = millis() + beepStepMs;
}

void pollBuzzer(unsigned long now) {
  if (beepRemaining == 0) return;
  if (now < beepNextToggleMs) return;

  if (beepToneOn) {
    noTone(Config::BUZZER_PIN);
    beepToneOn = false;
    beepRemaining--;
    if (beepRemaining > 0) {
      beepNextToggleMs = now + beepStepMs;
    }
  } else {
    tone(Config::BUZZER_PIN, beepFreqHz);
    beepToneOn = true;
    beepNextToggleMs = now + beepStepMs;
  }
}

// Extrae último octeto de IP (ej: "192.168.1.130" -> ".130") para caber en 8 chars
const char* shortHost(const char* host) {
  if (!host || host[0] == '\0') return "OFF";
  const char* dot = strrchr(host, '.');
  return dot ? dot : host;
}

void renderStatsPage(const CoordState& s, uint8_t page) {
  char l0[16], l1[16];

  switch (page) {
    case 0:  // Ambiente (Temp y Humedad)
      if (s.hasEnv) {
        snprintf(l0, sizeof(l0), "T:%4.1fC", s.temperatureC);
        snprintf(l1, sizeof(l1), "H:%4.1f%%", s.humidityPct);
      } else {
        strcpy(l0, "T: --.-C");
        strcpy(l1, "H: --.-%");
      }
      break;

    case 1:  // CO2 local (MQ-135) y gas remoto (SCD30)
      snprintf(l0, sizeof(l0), "CO2:%4d", static_cast<int>(s.localCo2Ppm));
      if (s.hasEnv) {
        snprintf(l1, sizeof(l1), "SCD:%4d", static_cast<int>(s.remoteGasPpm));
      } else {
        snprintf(l1, sizeof(l1), "RAW:%4d", s.mq135Raw);
      }
      break;

    case 2:  // Agua y válvula
      if (s.hasWater) {
        snprintf(l0, sizeof(l0), "H2O:%3d%%", static_cast<int>(s.tankLevelPct + 0.5f));
        snprintf(l1, sizeof(l1), "VLV:%s", s.valveOpen ? "OPEN" : "CLS");
      } else {
        strcpy(l0, "H2O: --%");
        strcpy(l1, "VLV: --");
      }
      break;

    case 3:  // Extractor y escotilla
      snprintf(l0, sizeof(l0), "FAN:%s", s.fanOn ? "ON" : "OFF");
      if (s.hasAccess) {
        snprintf(l1, sizeof(l1), "ESC:%s", s.hatchOpen ? "OPEN" : "CLS");
      } else {
        strcpy(l1, "ESC: --");
      }
      break;

    default:  // Broker MQTT activo + conteo de alertas
      if (!s.wifiConnected) {
        strcpy(l0, "WIFI OFF");
      } else if (!s.mqttConnected) {
        strcpy(l0, "MQ: OFF");
      } else {
        snprintf(l0, sizeof(l0), "%c%s", s.usingPrimaryBroker ? 'P' : 'S', shortHost(s.activeBroker));
      }
      if (s.activeAlertCount() > 0) {
        snprintf(l1, sizeof(l1), "ALR:%u !", s.activeAlertCount());
      } else {
        strcpy(l1, "OK  AL:0");
      }
      break;
  }

  writeLines(l0, l1);
}
}  // namespace

void initHmi() {
  pinMode(Config::BUZZER_PIN, OUTPUT);
  noTone(Config::BUZZER_PIN);

  lcd.begin(Config::LCD_COLS, Config::LCD_ROWS);
  lcd.clear();
  writeLines("BunkerOS", "COORD v1");
  startBeep(BeepKind::INFO);
}

void showHmiEvent(const char* line0, const char* line1, BeepKind beep) {
  pad8(eventLine0, line0);
  pad8(eventLine1, line1);
  eventUntilMs = millis() + Config::LCD_EVENT_MS;
  writeLines(eventLine0, eventLine1);
  startBeep(beep);
}

void loopHmi(const CoordState& state) {
  unsigned long now = millis();
  pollBuzzer(now);

  // Prioridad a banner de evento/alerta reciente
  if (eventUntilMs != 0 && now < eventUntilMs) {
    return;
  }
  eventUntilMs = 0;

  // Rotación de páginas cada LCD_PAGE_MS
  if (now - lastPageSwitchMs >= Config::LCD_PAGE_MS) {
    lastPageSwitchMs = now;
    currentPage = (currentPage + 1) % NUM_PAGES;
    renderStatsPage(state, currentPage);
    lastRenderMs = now;
    return;
  }

  // Refresco liviano de valores dentro de la misma página cada 500 ms
  if (now - lastRenderMs >= 500) {
    lastRenderMs = now;
    renderStatsPage(state, currentPage);
  }
}
