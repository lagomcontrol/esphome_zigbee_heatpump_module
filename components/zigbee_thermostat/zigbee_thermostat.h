#pragma once

#include "esphome/core/component.h"
#include "esphome/components/climate/climate.h"
#include "esphome/components/zigbee/zigbee_attribute_esp32.h"

namespace esphome::zigbee_thermostat {

using zigbee::ZigbeeAttribute;

class ZigbeeThermostat : public Component {
 public:
  void setup() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

  void set_climate(climate::Climate *c) { this->climate_ = c; }
  void set_zigbee(zigbee::ZigbeeComponent *zb) { this->zb_ = zb; }
  void set_endpoint(uint8_t ep) { this->endpoint_ = ep; }
  void set_local_temp_attr(ZigbeeAttribute *a) { this->local_temp_ = a; }
  void set_cool_sp_attr(ZigbeeAttribute *a) { this->cool_sp_ = a; }
  void set_heat_sp_attr(ZigbeeAttribute *a) { this->heat_sp_ = a; }
  void set_system_mode_attr(ZigbeeAttribute *a) { this->system_mode_ = a; }
  void set_running_state_attr(ZigbeeAttribute *a) { this->running_state_ = a; }
  void set_running_mode_attr(ZigbeeAttribute *a) { this->running_mode_ = a; }
  void set_fan_mode_attr(ZigbeeAttribute *a) { this->fan_mode_ = a; }

 public:
  // Select a mode from outside Zigbee too (e.g. the Dry / Fan Only switches); applies that mode's setpoint.
  void set_mode(climate::ClimateMode m);
  void set_limits(float min_c, float max_c) {
    this->min_c_ = min_c;
    this->max_c_ = max_c;
  }
  void set_default_setpoints(float heat, float cool) {
    this->heat_c_ = heat;
    this->cool_c_ = cool;
  }

 protected:
  void publish_(climate::Climate &c);
  void publish_setpoints_();
  float target_for_mode_(climate::ClimateMode m) const;
  void on_setpoint_(bool heating, int16_t raw);
  void on_system_mode_(uint8_t mode);
  void on_fan_mode_(uint8_t mode);

  climate::Climate *climate_{nullptr};
  zigbee::ZigbeeComponent *zb_{nullptr};
  uint8_t endpoint_{1};
  float heat_c_{21.0f};
  float cool_c_{24.0f};
  float min_c_{16.0f};
  float max_c_{31.0f};
  ZigbeeAttribute *local_temp_{nullptr};
  ZigbeeAttribute *cool_sp_{nullptr};
  ZigbeeAttribute *heat_sp_{nullptr};
  ZigbeeAttribute *system_mode_{nullptr};
  ZigbeeAttribute *running_state_{nullptr};
  ZigbeeAttribute *running_mode_{nullptr};
  ZigbeeAttribute *fan_mode_{nullptr};
};

}  // namespace esphome::zigbee_thermostat
