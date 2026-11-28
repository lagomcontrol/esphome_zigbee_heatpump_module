#include "zigbee_thermostat.h"
#include "esphome/core/log.h"
#include <algorithm>
#include <cmath>

namespace esphome::zigbee_thermostat {

static const char *const TAG = "zigbee_thermostat";

// ZCL Thermostat SystemMode
static constexpr uint8_t ZCL_MODE_OFF = 0x00;
static constexpr uint8_t ZCL_MODE_AUTO = 0x01;
static constexpr uint8_t ZCL_MODE_COOL = 0x03;
static constexpr uint8_t ZCL_MODE_HEAT = 0x04;
static constexpr uint8_t ZCL_MODE_FAN_ONLY = 0x07;
static constexpr uint8_t ZCL_MODE_DRY = 0x08;
// ZCL Fan Control FanMode
static constexpr uint8_t ZCL_FAN_OFF = 0x00;
static constexpr uint8_t ZCL_FAN_LOW = 0x01;
static constexpr uint8_t ZCL_FAN_MEDIUM = 0x02;
static constexpr uint8_t ZCL_FAN_HIGH = 0x03;
static constexpr uint8_t ZCL_FAN_ON = 0x04;
static constexpr uint8_t ZCL_FAN_AUTO = 0x05;
static constexpr uint8_t ZCL_FAN_SMART = 0x06;

static int16_t to_zcl_temp(float c) {
  if (std::isnan(c))
    return INT16_MIN;  // 0x8000 = invalid
  return static_cast<int16_t>(lroundf(c * 100.0f));
}

void ZigbeeThermostat::setup() {
  if (this->heat_sp_ != nullptr)
    this->heat_sp_->add_on_value_callback(
        [this](ezb_zcl_attribute_t a) { this->on_setpoint_(true, *static_cast<int16_t *>(a.data.value)); });
  if (this->cool_sp_ != nullptr)
    this->cool_sp_->add_on_value_callback(
        [this](ezb_zcl_attribute_t a) { this->on_setpoint_(false, *static_cast<int16_t *>(a.data.value)); });
  if (this->system_mode_ != nullptr)
    this->system_mode_->add_on_value_callback(
        [this](ezb_zcl_attribute_t a) { this->on_system_mode_(*static_cast<uint8_t *>(a.data.value)); });
  if (this->fan_mode_ != nullptr)
    this->fan_mode_->add_on_value_callback(
        [this](ezb_zcl_attribute_t a) { this->on_fan_mode_(*static_cast<uint8_t *>(a.data.value)); });

  this->climate_->add_on_state_callback([this](climate::Climate &c) { this->publish_(c); });
  this->publish_(*this->climate_);
}

// Zigbee exposes a standard dual-setpoint thermostat (what stock ZHA / Z2M expect); the Mitsubishi unit
// has one target. Heat uses the heating setpoint, cool and dry the cooling one, auto the midpoint.
float ZigbeeThermostat::target_for_mode_(climate::ClimateMode m) const {
  switch (m) {
    case climate::CLIMATE_MODE_HEAT:
      return this->heat_c_;
    case climate::CLIMATE_MODE_COOL:
    case climate::CLIMATE_MODE_DRY:
      return this->cool_c_;
    case climate::CLIMATE_MODE_HEAT_COOL:
    case climate::CLIMATE_MODE_AUTO:
      return roundf((this->heat_c_ + this->cool_c_)) / 2.0f;  // nearest 0.5
    default:
      return NAN;
  }
}

// The esp-zigbee thermostat server rejects a heating setpoint above the cooling setpoint (and a cooling
// setpoint below the heating one) with INVALID_VALUE before we ever see the write. Mitsubishi heat and
// cool ranges overlap completely (heat to 29 while cool is 24 is normal), so the setpoint that is not in
// use is parked at the end of the range: in heat mode cooling reads max, in cool/dry heating reads min,
// and when off / fan-only both are parked. The real values stay in heat_c_ / cool_c_ for when that mode
// is selected. Auto (heat_cool) shows both real values as a band.
void ZigbeeThermostat::publish_setpoints_() {
  float heat = this->heat_c_, cool = this->cool_c_;
  switch (this->climate_->mode) {
    case climate::CLIMATE_MODE_HEAT:
      cool = this->max_c_;
      break;
    case climate::CLIMATE_MODE_COOL:
    case climate::CLIMATE_MODE_DRY:
      heat = this->min_c_;
      break;
    case climate::CLIMATE_MODE_HEAT_COOL:
    case climate::CLIMATE_MODE_AUTO:
      if (heat > cool) {  // stored heat/cool can cross; show auto's band around its target instead
        float mid = this->target_for_mode_(this->climate_->mode);
        heat = std::max(this->min_c_, mid - 1.0f);
        cool = std::min(this->max_c_, mid + 1.0f);
      }
      break;
    default:
      heat = this->min_c_;
      cool = this->max_c_;
      break;
  }
  if (this->heat_sp_ != nullptr)
    this->heat_sp_->set_attr<int16_t>(to_zcl_temp(heat));
  if (this->cool_sp_ != nullptr)
    this->cool_sp_->set_attr<int16_t>(to_zcl_temp(cool));
}

void ZigbeeThermostat::publish_(climate::Climate &c) {
  if (this->local_temp_ != nullptr)
    this->local_temp_->set_attr<int16_t>(to_zcl_temp(c.current_temperature));

  // Follow setpoint changes made on the unit (IR remote, wall controller) into the matching setpoint.
  if (!std::isnan(c.target_temperature)) {
    float t = c.target_temperature;
    switch (c.mode) {
      case climate::CLIMATE_MODE_HEAT:
        this->heat_c_ = t;
        break;
      case climate::CLIMATE_MODE_COOL:
      case climate::CLIMATE_MODE_DRY:
        this->cool_c_ = t;
        break;
      case climate::CLIMATE_MODE_HEAT_COOL:
      case climate::CLIMATE_MODE_AUTO: {
        float shift = t - this->target_for_mode_(c.mode);  // keep the band, move it
        this->heat_c_ += shift;
        this->cool_c_ += shift;
        break;
      }
      default:
        break;
    }
  }
  uint8_t mode = ZCL_MODE_OFF;
  switch (c.mode) {
    case climate::CLIMATE_MODE_HEAT_COOL:
    case climate::CLIMATE_MODE_AUTO:
      mode = ZCL_MODE_AUTO;
      break;
    case climate::CLIMATE_MODE_COOL:
      mode = ZCL_MODE_COOL;
      break;
    case climate::CLIMATE_MODE_HEAT:
      mode = ZCL_MODE_HEAT;
      break;
    case climate::CLIMATE_MODE_FAN_ONLY:
      mode = ZCL_MODE_FAN_ONLY;
      break;
    case climate::CLIMATE_MODE_DRY:
      mode = ZCL_MODE_DRY;
      break;
    default:
      mode = ZCL_MODE_OFF;
      break;
  }
  if (this->system_mode_ != nullptr)
    this->system_mode_->set_attr<uint8_t>(mode);
  // After the mode, so a mode change reaches the coordinator before the setpoints parked for it.
  this->publish_setpoints_();

  uint16_t running = 0;
  uint8_t running_mode = ZCL_MODE_OFF;
  switch (c.action) {
    case climate::CLIMATE_ACTION_HEATING:
      running = 0x0001 | 0x0004;
      running_mode = ZCL_MODE_HEAT;
      break;
    case climate::CLIMATE_ACTION_COOLING:
    case climate::CLIMATE_ACTION_DRYING:
      running = 0x0002 | 0x0004;
      running_mode = ZCL_MODE_COOL;
      break;
    case climate::CLIMATE_ACTION_FAN:
    case climate::CLIMATE_ACTION_IDLE:
      running = (c.mode != climate::CLIMATE_MODE_OFF) ? 0x0004 : 0;
      break;
    default:
      break;
  }
  if (this->running_state_ != nullptr)
    this->running_state_->set_attr<uint16_t>(running);
  if (this->running_mode_ != nullptr)
    this->running_mode_->set_attr<uint8_t>(running_mode);

  // Standard ZCL fan modes only (what stock UIs show). Quiet reads as low and middle as high;
  // the Fan Speed number carries the exact setting.
  if (this->fan_mode_ != nullptr && c.fan_mode.has_value()) {
    uint8_t fan = ZCL_FAN_AUTO;
    switch (*c.fan_mode) {
      case climate::CLIMATE_FAN_QUIET:
      case climate::CLIMATE_FAN_LOW:
        fan = ZCL_FAN_LOW;
        break;
      case climate::CLIMATE_FAN_MEDIUM:
        fan = ZCL_FAN_MEDIUM;
        break;
      case climate::CLIMATE_FAN_MIDDLE:
      case climate::CLIMATE_FAN_HIGH:
        fan = ZCL_FAN_HIGH;
        break;
      default:
        fan = ZCL_FAN_AUTO;
        break;
    }
    this->fan_mode_->set_attr<uint8_t>(fan);
  }
}

void ZigbeeThermostat::on_setpoint_(bool heating, int16_t raw) {
  if (raw == INT16_MIN)
    return;
  float t = raw / 100.0f;
  // Heat and cool setpoints are independent (parking keeps the stack's heat <= cool rule satisfied).
  if (heating) {
    this->heat_c_ = t;
  } else {
    this->cool_c_ = t;
  }
  this->publish_setpoints_();
  float target = this->target_for_mode_(this->climate_->mode);
  ESP_LOGI(TAG, "Zigbee set %s setpoint %.1f (heat %.1f / cool %.1f)", heating ? "heating" : "cooling", t,
           this->heat_c_, this->cool_c_);
  if (std::isnan(target) || target == this->climate_->target_temperature)
    return;  // setpoint for another mode: stored, applied when that mode is selected
  auto call = this->climate_->make_call();
  call.set_target_temperature(target);
  call.perform();
}

void ZigbeeThermostat::on_system_mode_(uint8_t mode) {
  climate::ClimateMode m;
  switch (mode) {
    case ZCL_MODE_OFF:
      m = climate::CLIMATE_MODE_OFF;
      break;
    case ZCL_MODE_AUTO:
      m = this->climate_->get_traits().supports_mode(climate::CLIMATE_MODE_HEAT_COOL) ? climate::CLIMATE_MODE_HEAT_COOL
                                                                                       : climate::CLIMATE_MODE_AUTO;
      break;
    case ZCL_MODE_COOL:
      m = climate::CLIMATE_MODE_COOL;
      break;
    case ZCL_MODE_HEAT:
      m = climate::CLIMATE_MODE_HEAT;
      break;
    case ZCL_MODE_FAN_ONLY:
      m = climate::CLIMATE_MODE_FAN_ONLY;
      break;
    case ZCL_MODE_DRY:
      m = climate::CLIMATE_MODE_DRY;
      break;
    default:
      ESP_LOGW(TAG, "Unsupported Zigbee system mode 0x%02X", mode);
      this->publish_(*this->climate_);
      return;
  }
  this->set_mode(m);
}

void ZigbeeThermostat::set_mode(climate::ClimateMode m) {
  ESP_LOGI(TAG, "Set mode %s", LOG_STR_ARG(climate::climate_mode_to_string(m)));
  auto call = this->climate_->make_call();
  call.set_mode(m);
  float target = this->target_for_mode_(m);
  if (!std::isnan(target))
    call.set_target_temperature(target);  // the setpoint that belongs to the new mode
  call.perform();
}

void ZigbeeThermostat::on_fan_mode_(uint8_t mode) {
  climate::ClimateFanMode f;
  switch (mode) {
    case ZCL_FAN_LOW:
      f = climate::CLIMATE_FAN_LOW;
      break;
    case ZCL_FAN_MEDIUM:
      f = climate::CLIMATE_FAN_MEDIUM;
      break;
    case ZCL_FAN_HIGH:
    case ZCL_FAN_ON:
      f = climate::CLIMATE_FAN_HIGH;
      break;
    case ZCL_FAN_SMART:
      f = climate::CLIMATE_FAN_QUIET;
      break;
    case ZCL_FAN_OFF:
      this->set_mode(climate::CLIMATE_MODE_OFF);  // fan entity "off" = unit off
      return;
    case ZCL_FAN_AUTO:
    default:
      f = climate::CLIMATE_FAN_AUTO;
      break;
  }
  ESP_LOGI(TAG, "Zigbee set fan mode %u", mode);
  auto call = this->climate_->make_call();
  call.set_fan_mode(f);
  call.perform();
}

void ZigbeeThermostat::dump_config() {
  ESP_LOGCONFIG(TAG, "Zigbee Thermostat bridge (fan control: %s)", YESNO(this->fan_mode_ != nullptr));
}

}  // namespace esphome::zigbee_thermostat
