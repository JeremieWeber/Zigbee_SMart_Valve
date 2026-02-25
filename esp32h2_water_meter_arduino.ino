/**
 * ============================================================================
 * ESP32-H2 ZIGBEE WATER METER v2.2 - Version Arduino
 * ============================================================================
 *
 * Hardware: ESP32-H2-ZERO (Waveshare)
 * Pins: Pulse=4, Relay=5, LED=8, DS18B20=2
 *
 * ============================================================================
 */

#ifndef ZIGBEE_MODE_ED
#error "ERREUR: Sélectionner 'Zigbee ED (end device)' dans Tools->Zigbee mode"
#endif

#include "Zigbee.h"
#include "ZigbeeWaterMeter.h"
#include <DallasTemperature.h>
#include <OneWire.h>
#include <Preferences.h>
#include <math.h>

// PINS
#define PIN_PULSE 4
#define PIN_RELAY 5
#define PIN_LED 8
#define PIN_BOOT 9
#define PIN_DS18B20 0

// CONSTANTES
#define DEFAULT_K 660
#define MIN_K 1
#define MAX_K 10000
#define EP_WATER_METER 1
#define EP_SWITCH 2
#define EP_K_FACTOR 3
#define EP_TEMP 4

// OBJETS
ZigbeeWaterMeter *zbWaterMeter = NULL;
ZigbeeLight *zbRelay = NULL;
ZigbeeAnalog *zbKFactor = NULL;
ZigbeeTempSensor *zbTemp = NULL;
Preferences prefs;
OneWire oneWire(PIN_DS18B20);
DallasTemperature ds18b20(&oneWire);

// GLOBALES
volatile uint32_t isrPulseCount = 0;
uint32_t totalPulses = 0;
uint32_t pulsesPerLiter = DEFAULT_K;
double counter_m3 = 0.0;
double flowRate_m3h = 0.0;
float tempWater_C = 0.0f;
bool relayState = false;
bool zigbeeConnected = false;
bool identifyActive = false;

// TIMING
volatile unsigned long lastPulseMs = 0;
unsigned long lastCalcMs = 0;
unsigned long lastReportMs = 0;
unsigned long lastTempMs = 0;
unsigned long lastSaveMs = 0;
unsigned long lastLedMs = 0;
unsigned long identifyStartMs = 0;

void ledSet(uint8_t r, uint8_t g, uint8_t b) {
  neopixelWrite(PIN_LED, r, g, b);
}
void ledOff() { ledSet(0, 0, 0); }
void ledFlash(uint8_t r, uint8_t g, uint8_t b, uint16_t ms) {
  ledSet(r, g, b);
  delay(ms);
  ledOff();
}

void IRAM_ATTR pulseISR() {
  unsigned long now = millis();
  if ((now - lastPulseMs) >= 2) {
    isrPulseCount++;
    lastPulseMs = now;
  }
}

void onIdentify(uint16_t time) {
  Serial.printf("[ZIGBEE] Identify request for %us\n", time);
  identifyActive = true;
  identifyStartMs = millis();
}

void onRelayChange(bool state) {
  relayState = state;
  digitalWrite(PIN_RELAY, state ? HIGH : LOW);
  Serial.printf("\n[ZHA] >>> VANNE -> %s <<<\n\n", state ? "ON" : "OFF");
}

void onKFactorChange(float newK) {
  if (newK >= MIN_K && newK <= MAX_K) {
    pulsesPerLiter = (uint32_t)newK;
    prefs.begin("wm", false);
    prefs.putUInt("k", pulsesPerLiter);
    prefs.end();
    Serial.printf("[ZHA] >>> K-FACTOR -> %u <<<\n", pulsesPerLiter);
  }
}

void loadFromNVS() {
  prefs.begin("wm", true);
  pulsesPerLiter = prefs.getUInt("k", DEFAULT_K);
  totalPulses = prefs.getUInt("pulses", 0);
  counter_m3 = prefs.getDouble("counter", 0.0);
  prefs.end();
  Serial.printf("[NVS] Chargé : K=%u, Total=%u, Vol=%.4f m3\n", pulsesPerLiter,
                totalPulses, counter_m3);
}

void saveCounter() {
  prefs.begin("wm", false);
  prefs.putUInt("pulses", totalPulses);
  prefs.putDouble("counter", counter_m3);
  prefs.end();
}

void processFlow() {
  noInterrupts();
  uint32_t pulses = isrPulseCount;
  isrPulseCount = 0;
  interrupts();

  if (pulses > 0) {
    ledFlash(40, 0, 0, 30); // Flash rouge court
    totalPulses += pulses;
    counter_m3 += (double)pulses / (double)pulsesPerLiter / 1000.0;
    flowRate_m3h = (double)pulses * 3.6 / (double)pulsesPerLiter;
    Serial.printf("[EAU] +%u pul. | Total: %u | %.4f m3 | %.2f m3/h\n", pulses,
                  totalPulses, counter_m3, flowRate_m3h);
  } else {
    flowRate_m3h = 0.0;
  }
}

void reportToZigbee() {
  if (zigbeeConnected && zbWaterMeter) {
    // Mise à jour des attributs locaux
    // Le reporting est maintenant automatique via ZigbeeWaterMeter::setXX
    // (report=true)
    zbWaterMeter->setMeterReadingM3(counter_m3);
    zbWaterMeter->setFlowM3H(flowRate_m3h);

    if (zbTemp) {
      zbTemp->setTemperature(tempWater_C);
    }

    if (zbKFactor) {
      zbKFactor->setAnalogInput((float)pulsesPerLiter);
      // ZigbeeAnalog (standard) se charge du report interne si configuré
    }
  }
}

void processSerial() {
  if (!Serial.available())
    return;
  String cmd = Serial.readStringUntil('\n');
  cmd.trim();
  if (cmd == "status") {
    Serial.printf("\nSTATUS: Vol=%.4f m3, K=%u, Relay=%s, Zigbee=%d\n",
                  counter_m3, pulsesPerLiter, relayState ? "ON" : "OFF",
                  zigbeeConnected);
  } else if (cmd == "reset") {
    counter_m3 = 0;
    totalPulses = 0;
    saveCounter();
    Serial.println("Resetted.");
  } else if (cmd == "factory") {
    Serial.println("Factory Reset...");
    Zigbee.factoryReset();
  }
}

void setup() {
  // 1. SERIAL (USB CDC sur H2)
  Serial.begin(115200);

  // Flash de démarrage (Bleu)
  neopixelWrite(PIN_LED, 0, 0, 10);
  delay(3000); // Augmenté à 3s pour stabiliser la tension capteurs (H2)
  neopixelWrite(PIN_LED, 0, 0, 0);

  Serial.println("\n\n###########################################");
  Serial.println("#     ESP32-H2 WATER METER V3.6           #");
  Serial.println("###########################################\n");
  Serial.println("[INFO] DS18B20 sur GPIO 0 (v3.6 - BROADCAST)");
  Serial.flush();

  // 2. HARDWARE
  pinMode(PIN_PULSE, INPUT_PULLUP);
  pinMode(PIN_RELAY, OUTPUT);
  pinMode(PIN_BOOT, INPUT_PULLUP);
  pinMode(PIN_LED, OUTPUT);
  pinMode(PIN_DS18B20, INPUT_PULLUP);
  digitalWrite(PIN_RELAY, LOW);

  attachInterrupt(digitalPinToInterrupt(PIN_PULSE), pulseISR, FALLING);
  loadFromNVS();

  // 3. CAPTEURS
  ds18b20.begin();
  ds18b20.setWaitForConversion(false);
  ds18b20.setResolution(12);
  ds18b20.requestTemperatures();
  Serial.printf("[HW] DS18B20: %d sonde(s) détectée(s)\n",
                ds18b20.getDeviceCount());
  Serial.printf("[HW] Temp Pin (GPIO%d) state: %s\n", PIN_DS18B20,
                digitalRead(PIN_DS18B20) == HIGH ? "HIGH (OK)"
                                                 : "LOW (CHECK WIRING)");
  Serial.printf("[HW] Pulse Pin (GPIO%d) state: %s\n", PIN_PULSE,
                digitalRead(PIN_PULSE) == HIGH ? "HIGH" : "LOW");

  // 4. ZIGBEE
  Serial.println("[ZB] Initialisation des objets...");
  zbWaterMeter = new ZigbeeWaterMeter(EP_WATER_METER);
  zbRelay = new ZigbeeLight(EP_SWITCH);
  zbKFactor = new ZigbeeAnalog(EP_K_FACTOR);

  // Utiliser un modèle V3.8 pour forcer ZHA à recréer les entités et vider le
  // cache
  zbWaterMeter->setManufacturerAndModel("JWR-DEV", "WM-V3-8");
  zbWaterMeter->onIdentify(onIdentify);

  zbRelay->setManufacturerAndModel("JWR-DEV", "Vanne");
  zbRelay->onLightChange(onRelayChange);

  zbKFactor->setManufacturerAndModel("JWR-DEV", "Calibration");
  zbKFactor->addAnalogInput();
  zbKFactor->addAnalogOutput();
  zbKFactor->onAnalogOutputChange(onKFactorChange);

  zbTemp = new ZigbeeTempSensor(EP_TEMP);
  zbTemp->setManufacturerAndModel("JWR-DEV", "Sonde Eau");

  Zigbee.addEndpoint(zbWaterMeter);
  Zigbee.addEndpoint(zbRelay);
  Zigbee.addEndpoint(zbKFactor);
  Zigbee.addEndpoint(zbTemp);

  Zigbee.setRebootOpenNetwork(180);
  Serial.println("[ZB] Démarrage de la stack...");
  Serial.flush();

  if (!Zigbee.begin(ZIGBEE_END_DEVICE)) {
    Serial.println("[CRUCIAL] ÉCHEC INITIALISATION ZIGBEE!");
    while (1) {
      neopixelWrite(PIN_LED, 10, 0, 0);
      delay(200);
      neopixelWrite(PIN_LED, 0, 0, 0);
      delay(200);
    }
  }

  Serial.println("=== SYSTÈME PRÊT ===\n");
  lastCalcMs = lastReportMs = lastSaveMs = lastTempMs = lastLedMs = millis();
}

void loop() {
  unsigned long now = millis();
  bool conn = Zigbee.connected();
  if (conn != zigbeeConnected) {
    zigbeeConnected = conn;
    Serial.printf("\n[ZIGBEE] State change: %s\n",
                  conn ? "CONNECTED" : "DISCONNECTED");
  }

  // FLOW (1s)
  if (now - lastCalcMs >= 1000) {
    lastCalcMs = now;
    processFlow();
  }

  // HEARTBEAT + REPORT (30s)
  if (now - lastReportMs >= 30000) {
    lastReportMs = now;
    if (!identifyActive) {
      ledSet(0, 10, 0);
      delay(20);
      ledSet(0, 0, zigbeeConnected ? 30 : 0);
    }
    Serial.printf(
        "[HB] Vol: %.4f m3 | Flow: %.2f m3/h | T: %.2f C | Pulse Pin: %s\n",
        counter_m3, flowRate_m3h, tempWater_C,
        digitalRead(PIN_PULSE) == HIGH ? "HIGH" : "LOW");
    reportToZigbee();
  }

  // TEMPERATURE (10s)
  if (now - lastTempMs >= 10000) {
    lastTempMs = now;
    float t = ds18b20.getTempCByIndex(0);
    ds18b20.requestTemperatures();
    if (t != DEVICE_DISCONNECTED_C && t > -50.0f) {
      tempWater_C = t;
      if (zigbeeConnected && zbTemp)
        zbTemp->setTemperature(tempWater_C);
    } else {
      Serial.printf("[TEMP] Sensor error: %.2f (Check wiring/4.7k resistor)\n",
                    t);
    }
  }

  // SAVE (60s)
  if (now - lastSaveMs >= 60000) {
    lastSaveMs = now;
    saveCounter();
  }

  // LIRE CONSOLE POUR TESTS
  if (Serial.available()) {
    char c = Serial.read();
    if (c == 'p') {
      Serial.println("[CMD] Simulation d'une impulsion...");
      isrPulseCount++;
    }
  }

  // UI
  if (identifyActive) {
    if (now - identifyStartMs >= 5000) {
      identifyActive = false;
      ledOff();
    } else {
      ledSet(((now / 100) % 2) ? 50 : 0, ((now / 100) % 2) ? 50 : 0,
             ((now / 100) % 2) ? 50 : 0);
    }
  } else if (!zigbeeConnected) {
    uint8_t b = (uint8_t)((sin(now / 500.0) + 1.0) * 20.0);
    ledSet(0, 0, b);
  }

  // RESET (Factory reset if BOOT button held 5s)
  static unsigned long bootT = 0;
  if (digitalRead(PIN_BOOT) == LOW) {
    if (bootT == 0)
      bootT = now;
    if (now - bootT > 5000) {
      Serial.println("Factory Resetting...");
      Zigbee.factoryReset();
    }
  } else {
    bootT = 0;
  }

  processSerial();
  delay(1);
}
