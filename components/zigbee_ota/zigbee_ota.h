#pragma once

#include <atomic>
#include "esp_ota_ops.h"
#include "esphome/components/zigbee/zigbee_esp32.h"
#include "esphome/core/component.h"
#include "ezbee/zcl/cluster/ota_upgrade.h"

namespace esphome::zigbee_ota {

class ZigbeeOta : public Component {
 public:
  void set_zigbee(zigbee::ZigbeeComponent *zb) { this->zigbee_ = zb; }
  void set_image_info(uint8_t endpoint, uint16_t manufacturer_code, uint16_t image_type, uint32_t file_version) {
    this->endpoint_ = endpoint;
    this->manufacturer_code_ = manufacturer_code;
    this->image_type_ = image_type;
    this->file_version_ = file_version;
  }

  void setup() override;
  void loop() override;
  void dump_config() override;
  // Before the zigbee component, which registers the endpoints from its setup()
  float get_setup_priority() const override { return setup_priority::BUS; }

  // Runs on the Zigbee task with the stack lock held
  void on_progress(ezb_zcl_ota_upgrade_client_progress_message_t *msg);

 protected:
  bool start_(const ezb_zcl_ota_upgrade_client_progress_start_t &start);
  bool receive_(uint32_t file_offset, const uint8_t *data, size_t len);
  bool verify_();
  void query_();
  void daily_query_();
  void abort_();

  zigbee::ZigbeeComponent *zigbee_{nullptr};
  uint32_t file_version_{0};
  uint16_t manufacturer_code_{0};
  uint16_t image_type_{0};
  uint8_t endpoint_{1};

  // Download state, only touched on the Zigbee task
  const esp_partition_t *partition_{nullptr};
  esp_ota_handle_t handle_{0};
  std::atomic<bool> writing_{false};
  bool verified_{false};
  uint32_t total_size_{0};    // whole OTA file
  uint32_t received_{0};      // bytes of the OTA file consumed so far
  uint32_t header_len_{0};    // OTA file header length, 0 until parsed
  uint32_t image_size_{0};    // app image in the sub-element, 0 until parsed
  uint32_t image_written_{0};
  uint8_t head_[128];         // file header + sub-element header
  uint8_t head_len_{0};
  uint8_t logged_percent_{0};

  std::atomic<bool> reboot_pending_{false};
  bool pending_verify_{false};
};

}  // namespace esphome::zigbee_ota
