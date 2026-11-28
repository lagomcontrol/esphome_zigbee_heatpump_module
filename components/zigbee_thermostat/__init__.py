"""Expose an ESPHome climate entity as a native ZCL Thermostat (0x0201) + Fan Control (0x0202)
endpoint on ESP32-H2/C6 Zigbee. ZHA picks this up as a climate entity plus a fan entity.

Depends on the patched `zigbee` component in this repo (adds the two clusters to the helper).
"""

import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import climate
from esphome.const import CONF_ID, CONF_TYPE, CONF_VALUE
from esphome.core import CORE

from esphome.components.zigbee.const import ZigbeeAttribute, ZigbeeComponent, KEY_ZIGBEE
from esphome.components.zigbee.const_esp32 import (
    CONF_ATTRIBUTE_ID,
    CONF_ATTRIBUTES,
    CONF_CLUSTERS,
    DEVICE_TYPE,
    ROLE,
)
from esphome.components.zigbee.zigbee_ep_esp32 import add_ep
from esphome.components.zigbee.zigbee_esp32 import validate_attributes

DEPENDENCIES = ["zigbee", "climate"]
CODEOWNERS = ["@lagomcontrol"]

zt_ns = cg.esphome_ns.namespace("zigbee_thermostat")
ZigbeeThermostat = zt_ns.class_("ZigbeeThermostat", cg.Component)

CONF_CLIMATE_ID = "climate_id"
CONF_ZIGBEE_ID = "zigbee_id"
CONF_ENDPOINT = "endpoint"
CONF_MIN_SETPOINT = "min_setpoint"
CONF_MAX_SETPOINT = "max_setpoint"
CONF_FAN = "fan"
CONF_DEFAULT_HEAT = "default_heating_setpoint"
CONF_DEFAULT_COOL = "default_cooling_setpoint"
KEY_ATTRS = "zb_attrs"

THERMOSTAT = 0x0201
FAN_CONTROL = 0x0202

# (key, cluster, attr id, type, live?)  live attrs get a ZigbeeAttribute object we drive from C++
LIVE = [
    ("local_temp", THERMOSTAT, 0x0000, "INT16"),
    ("cool_sp", THERMOSTAT, 0x0011, "INT16"),
    ("heat_sp", THERMOSTAT, 0x0012, "INT16"),
    ("system_mode", THERMOSTAT, 0x001C, "ENUM8"),
    ("running_state", THERMOSTAT, 0x0029, "MAP16"),
    ("running_mode", THERMOSTAT, 0x001E, "ENUM8"),
]
LIVE_FAN = [
    ("fan_mode", FAN_CONTROL, 0x0000, "ENUM8"),
]


def _register_endpoint(config):
    if KEY_ATTRS in config:  # validation can run twice
        return config
    lo = int(round(config[CONF_MIN_SETPOINT] * 100))
    hi = int(round(config[CONF_MAX_SETPOINT] * 100))
    static_thermo = [
        (0x0003, "INT16", lo),  # AbsMinHeatSetpointLimit
        (0x0004, "INT16", hi),  # AbsMaxHeatSetpointLimit
        (0x0005, "INT16", lo),  # AbsMinCoolSetpointLimit
        (0x0006, "INT16", hi),  # AbsMaxCoolSetpointLimit
        (0x0015, "INT16", lo),  # MinHeatSetpointLimit
        (0x0016, "INT16", hi),  # MaxHeatSetpointLimit
        (0x0017, "INT16", lo),  # MinCoolSetpointLimit
        (0x0018, "INT16", hi),  # MaxCoolSetpointLimit
        (0x0019, "INT8", 0),  # MinSetpointDeadBand: allow heat == cool
        (0x001B, "ENUM8", 0x04),  # ControlSequenceOfOperation: cooling and heating
        (0x0040, "ENUM8", 0x04),  # ACType: heat pump + inverter
    ]
    live = LIVE + (LIVE_FAN if config[CONF_FAN] else [])
    clusters = {THERMOSTAT: [], FAN_CONTROL: []}
    attr_ids = {}
    # Start-up values until the heat pump reports. Never leave the setpoints at the INT16 "invalid"
    # sentinel (0x8000 = -327.68 C): HA shows that, and the stack rejects heating-setpoint writes
    # because heating must stay <= cooling - deadband.
    initial = {
        "cool_sp": int(round(config[CONF_DEFAULT_COOL] * 100)),
        "heat_sp": int(round(config[CONF_DEFAULT_HEAT] * 100)),
        "system_mode": 0x00,  # off
        "running_state": 0,
        "running_mode": 0x00,
        "fan_mode": 0x05,  # auto
    }
    for key, cl, aid, typ in live:
        attr = {CONF_ATTRIBUTE_ID: aid, CONF_TYPE: typ, CONF_ID: cv.declare_id(ZigbeeAttribute)(None)}
        if key in initial:
            attr[CONF_VALUE] = initial[key]
        validate_attributes(attr)
        clusters[cl].append(attr)
        attr_ids[key] = attr
    for aid, typ, val in static_thermo:
        attr = {CONF_ATTRIBUTE_ID: aid, CONF_TYPE: typ, CONF_VALUE: val, CONF_ID: None}
        validate_attributes(attr)
        clusters[THERMOSTAT].append(attr)
    if config[CONF_FAN]:
        attr = {CONF_ATTRIBUTE_ID: 0x0001, CONF_TYPE: "ENUM8", CONF_VALUE: 0x02, CONF_ID: None}  # LowMedHighAuto
        validate_attributes(attr)
        clusters[FAN_CONTROL].append(attr)
    ep = {
        DEVICE_TYPE: "THERMOSTAT",
        CONF_CLUSTERS: [
            {CONF_ID: "THERMOSTAT", ROLE: "SERVER", CONF_ATTRIBUTES: clusters[THERMOSTAT]},
        ],
    }
    if config[CONF_FAN]:
        ep[CONF_CLUSTERS].append({CONF_ID: "FAN_CONTROL", ROLE: "SERVER", CONF_ATTRIBUTES: clusters[FAN_CONTROL]})
    add_ep(ep, config[CONF_ENDPOINT], True)
    # keep the attribute dicts in our config so the ID pass names the declared IDs
    config[KEY_ATTRS] = attr_ids
    return config


CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(ZigbeeThermostat),
            cv.GenerateID(CONF_ZIGBEE_ID): cv.use_id(ZigbeeComponent),
            cv.Required(CONF_CLIMATE_ID): cv.use_id(climate.Climate),
            cv.Optional(CONF_ENDPOINT, default=1): cv.int_range(1, 239),
            cv.Optional(CONF_MIN_SETPOINT, default=16.0): cv.float_range(5, 35),
            cv.Optional(CONF_MAX_SETPOINT, default=31.0): cv.float_range(5, 35),
            cv.Optional(CONF_FAN, default=True): cv.boolean,
            cv.Optional(CONF_DEFAULT_HEAT, default=21.0): cv.float_range(5, 35),
            cv.Optional(CONF_DEFAULT_COOL, default=24.0): cv.float_range(5, 35),
        }
    ).extend(cv.COMPONENT_SCHEMA),
    _register_endpoint,
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    clim = await cg.get_variable(config[CONF_CLIMATE_ID])
    cg.add(var.set_climate(clim))
    cg.add(var.set_zigbee(await cg.get_variable(config[CONF_ZIGBEE_ID])))
    cg.add(var.set_endpoint(config[CONF_ENDPOINT]))
    cg.add(var.set_default_setpoints(config[CONF_DEFAULT_HEAT], config[CONF_DEFAULT_COOL]))
    cg.add(var.set_limits(config[CONF_MIN_SETPOINT], config[CONF_MAX_SETPOINT]))
    for key, attr in config[KEY_ATTRS].items():
        a = await cg.get_variable(attr[CONF_ID])
        cg.add(getattr(var, f"set_{key}_attr")(a))
