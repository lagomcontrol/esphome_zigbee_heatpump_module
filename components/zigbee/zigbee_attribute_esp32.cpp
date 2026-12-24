#include "zigbee_attribute_esp32.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"
#include "esphome/core/defines.h"
#ifdef USE_ESP32
#ifdef USE_ZIGBEE

namespace esphome::zigbee {

ESPHOME_LOG_TAG(TAG, "zigbee.attribute");

void ZigbeeAttribute::set_attr_() {
  if (!this->zb_->is_started()) {
    return;
  }
  if (esp_zigbee_lock_acquire(10 / portTICK_PERIOD_MS)) {
    ezb_zcl_status_t state = ezb_zcl_set_attr_value(this->endpoint_id_, this->cluster_id_, this->role_, this->attr_id_,
                                                    EZB_ZCL_STD_MANUF_CODE, this->value_p_, false);
    // cleared before report_() so it can disable the loop
    // when the report has to wait for join
    this->set_attr_requested_ = false;
    if (this->force_report_) {
      this->report_(true);
    }
    // Check for error
    if (state != EZB_ZCL_STATUS_SUCCESS) {
      ESP_LOGE(TAG, "Setting attribute 0x%04X on cluster 0x%04X failed, ZCL status: %u", this->attr_id_,
               this->cluster_id_, static_cast<unsigned>(state));
    }
    esp_zigbee_lock_release();
  }
}

ezb_err_t ZigbeeAttribute::send_report_cmd_() {
  ezb_zcl_report_attr_cmd_t cmd = {};
  cmd.cmd_ctrl.fc.direction = EZB_ZCL_CMD_DIRECTION_TO_CLI;
  cmd.cmd_ctrl.fc.dis_default_rsp = 1;
  cmd.cmd_ctrl.dst_addr.addr_mode = EZB_ADDR_MODE_SHORT;
  cmd.cmd_ctrl.dst_addr.u.short_addr = 0x0000;
  cmd.cmd_ctrl.dst_ep = 1;
  cmd.cmd_ctrl.src_ep = this->endpoint_id_;
  cmd.cmd_ctrl.cluster_id = this->cluster_id_;
  cmd.cmd_ctrl.fc.manuf_specific = 0;
  cmd.payload.attr_id = this->attr_id_;

  return ezb_zcl_report_attr_cmd_req(&cmd);
}

void ZigbeeAttribute::set_self_report(uint32_t min_ms, uint32_t max_ms) {
  this->self_max_ms_ = max_ms;
  this->set_interval(min_ms, [this]() { this->self_report_(); });
}

void ZigbeeAttribute::set_persist(float step) { this->persist_step_ = step; }

void ZigbeeAttribute::setup() {
  if (this->persist_step_ <= 0) {
    return;
  }
  // Fixed key ("LHP" + endpoint), so the value survives firmware updates and renamed sensors
  this->persist_pref_ = global_preferences->make_preference<float>(0x4C485000UL | this->endpoint_id_, true);
  float saved = 0;
  if (this->persist_pref_.load(&saved) && std::isfinite(saved) && saved > 0) {
    this->persist_saved_ = saved;
    // Only the attribute: the saved value is there to answer reads, it is not reported as a new reading
    *static_cast<float *>(this->value_p_) = saved;
    this->set_attr_requested_ = true;
    this->enable_loop();
  }
}

bool ZigbeeAttribute::persist_(float value) {
  if (this->persist_step_ <= 0) {
    return true;
  }
  if (value <= 0) {
    return false;
  }
  // A lower value means a different heat pump (or a reset meter): follow it
  if (value < this->persist_saved_ || value - this->persist_saved_ >= this->persist_step_) {
    if (this->persist_pref_.save(&value)) {
      this->persist_saved_ = value;
    }
  }
  return true;
}

void ZigbeeAttribute::self_report_() {
  // set_attr_requested_: the stack does not have the latest value yet, wait for the next round
  if (!this->self_has_value_ || this->set_attr_requested_ || !this->zb_->is_joined()) {
    return;
  }
  const uint32_t now = millis();
  if (!this->self_changed_ && now - this->self_last_ms_ < this->self_max_ms_) {
    return;
  }
  if (!esp_zigbee_lock_acquire(10 / portTICK_PERIOD_MS)) {
    return;  // still marked as changed, so the next round tries again
  }
  const ezb_err_t err = this->send_report_cmd_();
  esp_zigbee_lock_release();
  if (err != EZB_ERR_NONE) {
    ESP_LOGW(TAG, "Report from endpoint %u failed: %d", this->endpoint_id_, static_cast<int>(err));
    return;
  }
  this->self_changed_ = false;
  this->self_last_ms_ = now;
}

void ZigbeeAttribute::report_(bool has_lock) {
  if (!this->report_enabled) {
    return;
  }
  if (!this->zb_->is_joined()) {
    this->report_requested_ = true;
    if (!this->set_attr_requested_) {
      this->disable_loop();
    }
    return;
  }
  if (has_lock or esp_zigbee_lock_acquire(10 / portTICK_PERIOD_MS)) {
    this->send_report_cmd_();
    this->report_requested_ = false;
    if (!has_lock) {
      esp_zigbee_lock_release();
    }
  }
}

void ZigbeeAttribute::set_report(ZigbeeReportT report) {
  if (report == ZigbeeReportT::ZIGBEE_REPORT_DEFAULT || report == ZigbeeReportT::ZIGBEE_REPORT_COORDINATOR) {
    return;
  }
  this->report_enabled = true;
  if (report == ZigbeeReportT::ZIGBEE_REPORT_FORCE) {
    this->force_report_ = true;
  }
  this->zb_->add_on_join_callback([this](bool) {
    if (this->report_requested_) {
      this->enable_loop();
    }
  });
}

void ZigbeeAttribute::report() {
  if (!this->report_enabled) {
    return;
  }
  this->report_requested_ = true;
  this->enable_loop();
}

void ZigbeeAttribute::loop() {
  if (this->set_attr_requested_) {
    this->set_attr_();
  }

  if (this->report_requested_) {
    this->report_(false);
  }

  if (!this->report_requested_ && !this->set_attr_requested_) {
    this->disable_loop();
  }
}

}  // namespace esphome::zigbee

#endif
#endif
