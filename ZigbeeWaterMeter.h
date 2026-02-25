/**
 * ZigbeeWaterMeter.h
 *
 * Classe personnalisée pour un compteur d'eau Zigbee utilisant le vrai
 * cluster Metering (0x0702) reconnu nativement par Home Assistant ZHA
 *
 * Basé sur la bibliothèque Arduino ESP32 Zigbee
 */

#ifndef ZIGBEE_WATER_METER_H
#define ZIGBEE_WATER_METER_H

#include "ZigbeeEP.h"
#include "ha/esp_zigbee_ha_standard.h"

// Cluster Metering (Smart Energy)
#define CLUSTER_ID_METERING 0x0702

// Attributs du cluster Metering
#define ATTR_CURRENT_SUMMATION_DELIVERED 0x0000
#define ATTR_INSTANTANEOUS_DEMAND 0x0400
#define ATTR_UNIT_OF_MEASURE 0x0300
#define ATTR_MULTIPLIER 0x0301
#define ATTR_DIVISOR 0x0302
#define ATTR_SUMMATION_FORMATTING 0x0303
#define ATTR_DEMAND_FORMATTING 0x0304
#define ATTR_METERING_DEVICE_TYPE 0x0306

// Valeurs pour le type de compteur
#define METERING_DEVICE_TYPE_WATER 0x02 // Compteur d'eau

// Unités de mesure
#define UNIT_OF_MEASURE_CUBIC_METER 0x01 // m³

/**
 * Classe ZigbeeWaterMeter
 *
 * Expose un compteur d'eau Zigbee standard compatible ZHA
 */
class ZigbeeWaterMeter : public ZigbeeEP {
public:
  ZigbeeWaterMeter(uint8_t endpoint);
  ~ZigbeeWaterMeter();

  // Configuration
  void setDivisor(uint32_t divisor); // Diviseur pour la précision (ex: 10000
                                     // pour 4 décimales)

  // Mise à jour des valeurs
  bool setMeterReading(uint64_t reading); // Valeur brute du compteur
  bool setFlow(int32_t flow);             // Débit brut (selon diviseur)

  // Helpers avec conversion automatique
  bool setMeterReadingM3(double m3); // Compteur en m³ (converti selon diviseur)
  bool setFlowM3H(double m3h);       // Débit en m³/h (converti selon diviseur)

  // Reporting automatique activé via set_attribute_val(..., true)

private:
  uint32_t _divisor;
  uint64_t _currentReading;
  int32_t _currentFlow;

  void createClusters();
};

#endif // ZIGBEE_WATER_METER_H
