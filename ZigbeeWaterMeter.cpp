/**
 * ZigbeeWaterMeter.cpp
 *
 * Implémentation du compteur d'eau Zigbee avec cluster Metering standard
 */

#include "ZigbeeWaterMeter.h"
#include "esp_zigbee_cluster.h"
#include "zcl/esp_zigbee_zcl_command.h"
#include "zcl/esp_zigbee_zcl_common.h"

// Logging
static const char *TAG = "ZigbeeWaterMeter";

// Valeurs statiques pour les attributs du cluster Metering
// (doivent rester en mémoire après createClusters())
static uint32_t s_multiplier = 1;
static uint32_t s_divisor = 1;
static uint8_t s_demand_format = 0x00; // 0 décimales
static int32_t s_demand = 0;

/**
 * Constructeur
 */
ZigbeeWaterMeter::ZigbeeWaterMeter(uint8_t endpoint) : ZigbeeEP(endpoint) {
  _device_id = ESP_ZB_HA_METER_INTERFACE_DEVICE_ID; // 0x0053
  _divisor = 1;                                     // 1:1 (Liters)
  _currentReading = 0;
  _currentFlow = 0;

  // Synchroniser le diviseur statique
  s_divisor = _divisor;

  // Créer les clusters
  createClusters();

  log_d("Water Meter created on endpoint %d", endpoint);
}

ZigbeeWaterMeter::~ZigbeeWaterMeter() {}

/**
 * Création des clusters Zigbee
 */
void ZigbeeWaterMeter::createClusters() {
  // Créer la liste de clusters
  _cluster_list = esp_zb_zcl_cluster_list_create();

  // ===== Basic Cluster (obligatoire) =====
  esp_zb_basic_cluster_cfg_t basic_cfg = {
      .zcl_version = ESP_ZB_ZCL_BASIC_ZCL_VERSION_DEFAULT_VALUE,
      .power_source = ESP_ZB_ZCL_BASIC_POWER_SOURCE_DEFAULT_VALUE,
  };
  esp_zb_cluster_list_add_basic_cluster(_cluster_list,
                                        esp_zb_basic_cluster_create(&basic_cfg),
                                        ESP_ZB_ZCL_CLUSTER_SERVER_ROLE);

  // ===== Identify Cluster (obligatoire) =====
  esp_zb_identify_cluster_cfg_t identify_cfg = {.identify_time = 0};
  esp_zb_cluster_list_add_identify_cluster(
      _cluster_list, esp_zb_identify_cluster_create(&identify_cfg),
      ESP_ZB_ZCL_CLUSTER_SERVER_ROLE);

  // ===== Metering Cluster 0x0702 (compteur d'eau) =====
  // Initialiser la struct avec memset pour être sûr
  esp_zb_metering_cluster_cfg_t metering_cfg;
  memset(&metering_cfg, 0, sizeof(metering_cfg));

  // Attributs obligatoires
  metering_cfg.current_summation_delivered.low = 0;
  metering_cfg.current_summation_delivered.high = 0;
  metering_cfg.status = 0x00;
  metering_cfg.uint_of_measure = 0x07; // 0x07 = LITERS (0x06 was BTU)
  // 0 décimales => 0x00
  metering_cfg.summation_formatting = 0x00;
  metering_cfg.metering_device_type = METERING_DEVICE_TYPE_WATER; // 0x02

  // Créer le cluster avec les attributs obligatoires via l'API SDK
  esp_zb_attribute_list_t *metering_cluster =
      esp_zb_metering_cluster_create(&metering_cfg);

  // Attributs OPTIONNELS : pointeurs vers variables STATIQUES (durée de vie
  // permanente)
  esp_zb_cluster_add_attr(metering_cluster, CLUSTER_ID_METERING,
                          ATTR_MULTIPLIER, ESP_ZB_ZCL_ATTR_TYPE_U24,
                          ESP_ZB_ZCL_ATTR_ACCESS_READ_ONLY, &s_multiplier);

  esp_zb_cluster_add_attr(metering_cluster, CLUSTER_ID_METERING, ATTR_DIVISOR,
                          ESP_ZB_ZCL_ATTR_TYPE_U24,
                          ESP_ZB_ZCL_ATTR_ACCESS_READ_ONLY, &s_divisor);

  esp_zb_cluster_add_attr(metering_cluster, CLUSTER_ID_METERING,
                          ATTR_DEMAND_FORMATTING, ESP_ZB_ZCL_ATTR_TYPE_8BITMAP,
                          ESP_ZB_ZCL_ATTR_ACCESS_READ_ONLY, &s_demand_format);

  esp_zb_cluster_add_attr(metering_cluster, CLUSTER_ID_METERING,
                          ATTR_INSTANTANEOUS_DEMAND, ESP_ZB_ZCL_ATTR_TYPE_S24,
                          ESP_ZB_ZCL_ATTR_ACCESS_READ_ONLY, &s_demand);

  // Ajouter le cluster Metering à la liste via l'API dédiée
  esp_zb_cluster_list_add_metering_cluster(_cluster_list, metering_cluster,
                                           ESP_ZB_ZCL_CLUSTER_SERVER_ROLE);

  // Configuration de l'endpoint
  _ep_config = {.endpoint = _endpoint,
                .app_profile_id = ESP_ZB_AF_HA_PROFILE_ID,
                .app_device_id = _device_id,
                .app_device_version = 0};

  log_d("Metering cluster created with divisor %lu", _divisor);
}

/**
 * Définir le diviseur (précision)
 */
void ZigbeeWaterMeter::setDivisor(uint32_t divisor) {
  // Diviseur fixé à 10000 dans HA pour éviter les désynchronisations ZHA
  _divisor = 1;
  s_divisor = 1;
}

/**
 * Définir la lecture du compteur (valeur brute)
 */
bool ZigbeeWaterMeter::setMeterReading(uint64_t reading) {
  _currentReading = reading;

  // REVERT: Utilisation du type officiel esp_zb_uint48_t
  esp_zb_uint48_t summation;
  summation.low = (uint32_t)(reading & 0xFFFFFFFF);
  summation.high = (uint16_t)((reading >> 32) & 0xFFFF);

  esp_zb_lock_acquire(portMAX_DELAY);
  // FORCE: is_check_access = false (fix 0x88 ReadOnly error)
  esp_err_t ret = esp_zb_zcl_set_attribute_val(
      _endpoint, CLUSTER_ID_METERING, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE,
      ATTR_CURRENT_SUMMATION_DELIVERED, &summation, false);

  // Force report Multiplier/Divisor (Handshake pour HA)
  esp_zb_zcl_set_attribute_val(_endpoint, CLUSTER_ID_METERING,
                               ESP_ZB_ZCL_CLUSTER_SERVER_ROLE, ATTR_DIVISOR,
                               &s_divisor, false);
  esp_zb_zcl_set_attribute_val(_endpoint, CLUSTER_ID_METERING,
                               ESP_ZB_ZCL_CLUSTER_SERVER_ROLE, ATTR_MULTIPLIER,
                               &s_multiplier, false);

  esp_zb_lock_release();

  // BROADCAST: Forcer le report radio immédiat à ZHA (Coordinateur 0x0000)
  esp_zb_zcl_report_attr_cmd_t report_cmd;
  memset(&report_cmd, 0, sizeof(report_cmd));
  report_cmd.address_mode =
      (esp_zb_zcl_address_mode_t)2; // ESP_ZB_APS_ADDR_MODE_16_ENDP_PRESENT
  report_cmd.zcl_basic_cmd.dst_addr_u.addr_short = 0x0000;
  report_cmd.zcl_basic_cmd.dst_endpoint = 0x01;
  report_cmd.zcl_basic_cmd.src_endpoint = _endpoint;
  report_cmd.clusterID = CLUSTER_ID_METERING;
  report_cmd.attributeID = ATTR_CURRENT_SUMMATION_DELIVERED;
  report_cmd.direction = (uint8_t)ESP_ZB_ZCL_CMD_DIRECTION_TO_CLI;

  esp_zb_zcl_report_attr_cmd_req(&report_cmd);

  Serial.printf("[ZB] Set summation %llu Litres: %s (0x%X)\n", reading,
                (ret == ESP_OK) ? "OK" : "FAIL", ret);

  if (ret != ESP_OK) {
    log_e("Failed to set summation: %d", ret);
    return false;
  }
  return true;
}

/**
 * Définir le débit (valeur brute)
 */
bool ZigbeeWaterMeter::setFlow(int32_t flow) {
  _currentFlow = flow;

  esp_zb_lock_acquire(portMAX_DELAY);
  // FORCE: is_check_access = false (fix 0x88 ReadOnly error)
  esp_err_t ret = esp_zb_zcl_set_attribute_val(
      _endpoint, CLUSTER_ID_METERING, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE,
      ATTR_INSTANTANEOUS_DEMAND, &_currentFlow, false);
  esp_zb_lock_release();

  // BROADCAST: Forcer le report radio immédiat à ZHA (Coordinateur 0x0000)
  esp_zb_zcl_report_attr_cmd_t flow_report_cmd;
  memset(&flow_report_cmd, 0, sizeof(flow_report_cmd));
  flow_report_cmd.address_mode =
      (esp_zb_zcl_address_mode_t)2; // ESP_ZB_APS_ADDR_MODE_16_ENDP_PRESENT
  flow_report_cmd.zcl_basic_cmd.dst_addr_u.addr_short = 0x0000;
  flow_report_cmd.zcl_basic_cmd.dst_endpoint = 0x01;
  flow_report_cmd.zcl_basic_cmd.src_endpoint = _endpoint;
  flow_report_cmd.clusterID = CLUSTER_ID_METERING;
  flow_report_cmd.attributeID = ATTR_INSTANTANEOUS_DEMAND;
  flow_report_cmd.direction = (uint8_t)ESP_ZB_ZCL_CMD_DIRECTION_TO_CLI;

  esp_zb_zcl_report_attr_cmd_req(&flow_report_cmd);

  Serial.printf("[ZB] Set flow %ld: %s (0x%X)\n", _currentFlow,
                (ret == ESP_OK) ? "OK" : "FAIL", ret);

  if (ret != ESP_OK) {
    log_e("Failed to set flow: %d", ret);
    return false;
  }
  return true;
}

/**
 * Définir le compteur en m³
 */
bool ZigbeeWaterMeter::setMeterReadingM3(double m3) {
  // On envoie en Litres pour un diviseur de 1 (1:1)
  uint64_t raw = (uint64_t)(m3 * 1000.0);
  return setMeterReading(raw);
}

/**
 * Définir le débit en m³/h
 */
bool ZigbeeWaterMeter::setFlowM3H(double m3h) {
  // Débit en L/h (entier) pour simplicité v3.5
  int32_t raw = (int32_t)(m3h * 1000.0);
  return setFlow(raw);
}
