#include "zigbee_ota.h"

#include <algorithm>
#include <cinttypes>
#include <cstring>
#include "esp_app_desc.h"
#include "esphome/core/application.h"
#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"
#include "esphome/core/log.h"

namespace esphome::zigbee_ota {

static const char *const TAG = "zigbee_ota";

// A new image must run this long, joined to its network, before it is kept.
static constexpr uint32_t CONFIRM_AFTER_MS = 60000;

// Z2M only looks for updates when the device asks, so ask after boot and then daily. The random delay keeps a
// house full of modules from asking at the same moment after a power cut.
static constexpr uint32_t FIRST_QUERY_MIN_MS = 2 * 60 * 1000;
static constexpr uint32_t FIRST_QUERY_JITTER_MS = 8 * 60 * 1000;
static constexpr uint32_t QUERY_INTERVAL_MS = 24 * 60 * 60 * 1000;
static constexpr uint32_t QUERY_RETRY_TIMEOUT_ID = 0;

static constexpr size_t OTA_HEADER_MIN = 56;  // mandatory part of the OTA file header
static constexpr size_t ELEMENT_HEADER = 6;   // tag (2) + length (4)
static constexpr uint16_t TAG_UPGRADE_IMAGE = 0x0000;

static ZigbeeOta *global_ota = nullptr;  // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static uint16_t le16(const uint8_t *p) { return p[0] | (p[1] << 8); }
static uint32_t le32(const uint8_t *p) { return le16(p) | (static_cast<uint32_t>(le16(p + 2)) << 16); }

void ZigbeeOta::setup() {
  global_ota = this;
  this->zigbee_->set_ota_client(
      this->endpoint_, this->manufacturer_code_, this->image_type_, this->file_version_,
      [](void *msg) { global_ota->on_progress(static_cast<ezb_zcl_ota_upgrade_client_progress_message_t *>(msg)); });

  esp_ota_img_states_t state;
  if (esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) == ESP_OK) {
    this->pending_verify_ = state == ESP_OTA_IMG_PENDING_VERIFY;
  }

  this->set_timeout(FIRST_QUERY_MIN_MS + random_uint32() % FIRST_QUERY_JITTER_MS, [this]() { this->daily_query_(); });
}

void ZigbeeOta::loop() {
  if (this->reboot_pending_) {
    this->reboot_pending_ = false;
    ESP_LOGI(TAG, "Rebooting into the new firmware");
    this->set_timeout(1000, []() { App.safe_reboot(); });
  }
  if (this->pending_verify_ && millis() > CONFIRM_AFTER_MS && this->zigbee_->is_joined()) {
    this->pending_verify_ = false;
    if (esp_ota_mark_app_valid_cancel_rollback() == ESP_OK) {
      ESP_LOGI(TAG, "New firmware confirmed");
    } else {
      ESP_LOGE(TAG, "Could not confirm the new firmware");
    }
  }
}

// Not set_interval(): ESPHome runs the first interval within seconds of boot, which defeats the random delay
void ZigbeeOta::daily_query_() {
  this->query_();
  this->set_timeout(QUERY_INTERVAL_MS, [this]() { this->daily_query_(); });
}

// Asks the coordinator for a newer image. Z2M answers "none" and flags the update in its UI, unless the user has
// scheduled the update; then it answers with the image and the stack starts the download.
void ZigbeeOta::query_() {
  if (!this->zigbee_->is_joined() || this->writing_)
    return;
  if (!esp_zigbee_lock_acquire(10 / portTICK_PERIOD_MS)) {
    this->set_timeout(QUERY_RETRY_TIMEOUT_ID, 1000, [this]() { this->query_(); });
    return;
  }
  ezb_zcl_ota_upgrade_query_next_image_req_cmd_t cmd = {};
  cmd.cmd_ctrl.dst_addr.addr_mode = EZB_ADDR_MODE_SHORT;
  cmd.cmd_ctrl.dst_addr.u.short_addr = 0x0000;  // coordinator
  cmd.cmd_ctrl.dst_ep = 1;
  cmd.cmd_ctrl.src_ep = this->endpoint_;
  cmd.payload.manuf_code = this->manufacturer_code_;
  cmd.payload.image_type = this->image_type_;
  cmd.payload.file_version = this->file_version_;
  ezb_err_t err = ezb_zcl_ota_upgrade_query_next_image_cmd_req(&cmd);
  esp_zigbee_lock_release();
  if (err == EZB_ERR_NONE) {
    ESP_LOGD(TAG, "Asked the coordinator for updates");
  } else {
    ESP_LOGW(TAG, "Update query failed: 0x%x", static_cast<unsigned>(err));
  }
}

void ZigbeeOta::dump_config() {
  ESP_LOGCONFIG(TAG,
                "Zigbee OTA client\n"
                "  Endpoint: %u\n"
                "  Manufacturer code: 0x%04X, image type: 0x%04X\n"
                "  File version: 0x%08" PRIX32 "\n"
                "  Running from: %s%s",
                this->endpoint_, this->manufacturer_code_, this->image_type_, this->file_version_,
                esp_ota_get_running_partition()->label, this->pending_verify_ ? " (new, not confirmed yet)" : "");
}

void ZigbeeOta::on_progress(ezb_zcl_ota_upgrade_client_progress_message_t *msg) {
  bool ok = true;
  switch (msg->in.progress) {
    case EZB_ZCL_OTA_UPGRADE_PROGRESS_START:
      ok = this->start_(msg->in.start);
      break;
    case EZB_ZCL_OTA_UPGRADE_PROGRESS_RECEIVING:
      ok = this->receive_(msg->in.receiving.file_offset, msg->in.receiving.block, msg->in.receiving.block_size);
      break;
    case EZB_ZCL_OTA_UPGRADE_PROGRESS_CHECK:
      // Verify here rather than in APPLY, so the coordinator is told about a bad image
      ok = this->verify_();
      break;
    case EZB_ZCL_OTA_UPGRADE_PROGRESS_APPLY: {
      ok = this->verified_ && esp_ota_set_boot_partition(this->partition_) == ESP_OK;
      if (!ok)
        ESP_LOGE(TAG, "Could not switch to the new firmware");
    } break;
    case EZB_ZCL_OTA_UPGRADE_PROGRESS_FINISH:
      ok = this->verified_;
      if (ok)
        this->reboot_pending_ = true;
      break;
    case EZB_ZCL_OTA_UPGRADE_PROGRESS_ABORT:
      ESP_LOGW(TAG, "Update aborted, keeping the current firmware");
      this->abort_();
      break;
    default:
      break;
  }
  if (!ok)
    this->abort_();
  msg->out.result = ok ? EZB_ZCL_STATUS_SUCCESS : EZB_ZCL_STATUS_ABORT;
}

bool ZigbeeOta::start_(const ezb_zcl_ota_upgrade_client_progress_start_t &start) {
  this->abort_();
  this->verified_ = false;
  if (start.manuf_code != this->manufacturer_code_ || start.image_type != this->image_type_) {
    ESP_LOGE(TAG, "Not our image (0x%04X / 0x%04X)", start.manuf_code, start.image_type);
    return false;
  }
  this->partition_ = esp_ota_get_next_update_partition(nullptr);
  if (this->partition_ == nullptr || start.image_size > this->partition_->size) {
    ESP_LOGE(TAG, "No room for a %" PRIu32 " byte image", start.image_size);
    return false;
  }
  // esp_ota_begin() refuses while the running image is on probation; it got far enough to download, so keep it
  esp_ota_mark_app_valid_cancel_rollback();
  // Sequential writes erase sector by sector instead of blocking the radio for a whole partition erase
  esp_err_t err = esp_ota_begin(this->partition_, OTA_WITH_SEQUENTIAL_WRITES, &this->handle_);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "esp_ota_begin: %s", esp_err_to_name(err));
    return false;
  }
  this->writing_ = true;
  this->total_size_ = start.image_size;
  this->received_ = this->header_len_ = this->image_size_ = this->image_written_ = 0;
  this->head_len_ = this->logged_percent_ = 0;
  ESP_LOGI(TAG, "Downloading version 0x%08" PRIX32 " (%" PRIu32 " bytes) to %s", start.file_version, start.image_size,
           this->partition_->label);
  return true;
}

// Blocks carry the OTA file from byte 0: file header, sub-element header, app image.
bool ZigbeeOta::receive_(uint32_t file_offset, const uint8_t *data, size_t len) {
  if (!this->writing_ || data == nullptr)
    return false;
  if (file_offset > this->received_) {
    ESP_LOGE(TAG, "Gap in the download: got offset %" PRIu32 ", expected %" PRIu32, file_offset, this->received_);
    return false;
  }
  const uint32_t skip = this->received_ - file_offset;  // a repeated block
  if (skip >= len)
    return true;
  data += skip;
  len -= skip;
  if (len > this->total_size_ - this->received_) {
    ESP_LOGE(TAG, "More data than announced");
    return false;
  }
  this->received_ += len;

  while (len > 0 && this->image_size_ == 0) {
    const size_t need = (this->header_len_ == 0 ? OTA_HEADER_MIN : this->header_len_ + ELEMENT_HEADER);
    const size_t take = std::min(len, need - this->head_len_);
    memcpy(this->head_ + this->head_len_, data, take);
    this->head_len_ += take;
    data += take;
    len -= take;
    if (this->head_len_ < need)
      return true;
    if (this->header_len_ == 0) {
      this->header_len_ = le16(this->head_ + 6);
      if (le32(this->head_) != EZB_ZCL_OTA_FILE_IDENTIFIER || this->header_len_ < OTA_HEADER_MIN ||
          this->header_len_ + ELEMENT_HEADER > sizeof(this->head_)) {
        ESP_LOGE(TAG, "Not a Zigbee OTA file");
        return false;
      }
      continue;
    }
    const uint8_t *element = this->head_ + this->header_len_;
    this->image_size_ = le32(element + 2);
    if (le16(element) != TAG_UPGRADE_IMAGE || this->image_size_ == 0 ||
        this->image_size_ != this->total_size_ - this->header_len_ - ELEMENT_HEADER) {
      ESP_LOGE(TAG, "Unexpected OTA file layout");
      return false;
    }
  }
  if (len == 0)
    return true;

  esp_err_t err = esp_ota_write(this->handle_, data, len);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "esp_ota_write: %s", esp_err_to_name(err));
    return false;
  }
  this->image_written_ += len;
  const uint8_t percent = static_cast<uint64_t>(this->received_) * 100 / this->total_size_;
  if (percent >= this->logged_percent_ + 5) {
    this->logged_percent_ = percent;
    ESP_LOGI(TAG, "Downloaded %u%%", percent);
  }
  return true;
}

bool ZigbeeOta::verify_() {
  if (!this->writing_ || this->image_size_ == 0 || this->image_written_ != this->image_size_) {
    ESP_LOGE(TAG, "Download incomplete");
    return false;
  }
  this->writing_ = false;  // esp_ota_end() frees the handle, also when it fails
  esp_err_t err = esp_ota_end(this->handle_);  // checks chip type, segments and SHA-256
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "Image check failed: %s", esp_err_to_name(err));
    return false;
  }
  esp_app_desc_t desc;
  if (esp_ota_get_partition_description(this->partition_, &desc) != ESP_OK ||
      strncmp(desc.project_name, esp_app_get_description()->project_name, sizeof(desc.project_name)) != 0) {
    ESP_LOGE(TAG, "Image is for another product");
    return false;
  }
  this->verified_ = true;
  ESP_LOGI(TAG, "Image verified");
  return true;
}

void ZigbeeOta::abort_() {
  if (this->writing_)
    esp_ota_abort(this->handle_);
  this->writing_ = false;
}

}  // namespace esphome::zigbee_ota
