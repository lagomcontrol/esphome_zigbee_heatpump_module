"""Zigbee OTA client (ZCL OTA Upgrade cluster 0x0019) for the patched ESP32 `zigbee` component."""

import re

import esphome.codegen as cg
from esphome.components.esp32 import add_idf_sdkconfig_option
from esphome.components.zigbee import ZigbeeComponent
import esphome.config_validation as cv
from esphome.const import CONF_ID, CONF_VERSION

DEPENDENCIES = ["zigbee"]
CODEOWNERS = []

zigbee_ota_ns = cg.esphome_ns.namespace("zigbee_ota")
ZigbeeOta = zigbee_ota_ns.class_("ZigbeeOta", cg.Component)

CONF_ZIGBEE_ID = "zigbee_id"
CONF_ENDPOINT = "endpoint"
CONF_MANUFACTURER_CODE = "manufacturer_code"
CONF_IMAGE_TYPE = "image_type"


def semver_to_file_version(value):
    """1.2.3 -> 0x01020300. tools/make_ota.py must use the same mapping."""
    match = re.fullmatch(r"(\d+)\.(\d+)\.(\d+)", cv.string_strict(value))
    if not match or any(int(p) > 255 for p in match.groups()):
        raise cv.Invalid("version must be X.Y.Z with each part 0-255")
    major, minor, patch = (int(p) for p in match.groups())
    return major << 24 | minor << 16 | patch << 8


CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(ZigbeeOta),
        cv.GenerateID(CONF_ZIGBEE_ID): cv.use_id(ZigbeeComponent),
        cv.Optional(CONF_ENDPOINT, default=1): cv.int_range(1, 239),
        cv.Required(CONF_MANUFACTURER_CODE): cv.hex_uint16_t,
        cv.Required(CONF_IMAGE_TYPE): cv.hex_uint16_t,
        cv.Required(CONF_VERSION): semver_to_file_version,
    }
).extend(cv.COMPONENT_SCHEMA)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add(var.set_zigbee(await cg.get_variable(config[CONF_ZIGBEE_ID])))
    cg.add(
        var.set_image_info(
            config[CONF_ENDPOINT], config[CONF_MANUFACTURER_CODE], config[CONF_IMAGE_TYPE], config[CONF_VERSION]
        )
    )
    # A new image boots on probation: zigbee_ota.cpp marks it valid, otherwise the bootloader goes back to the
    # previous slot. ESPHome only allows its own enable_ota_rollback with `ota:` + `safe_mode:`, so set it here.
    # Without the define, ESPHome marks every image valid at boot (esp32/hal.cpp).
    add_idf_sdkconfig_option("CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE", True)
    cg.add_define("USE_OTA_ROLLBACK")
