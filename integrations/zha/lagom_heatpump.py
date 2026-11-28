"""ZHA quirk for the Lagom Control heat pump module (LC-HP-ZB1).

Firmware already exposes the sensors (EP2-7) and numbers (EP8-9) with names and units, and ZHA
creates those by itself. This quirk only fixes the climate entity: ZHA derives HVAC modes from
ControlSequenceOfOperation (0x04 -> off/heat_cool/cool/heat), which leaves out fan only and dry.

Install: copy this file to /config/custom_zha_quirks/ and add to configuration.yaml
    zha:
      custom_quirks_path: /config/custom_zha_quirks/
then restart HA and reconfigure (or re-pair) the device.
"""

from zigpy.zcl.clusters.hvac import Thermostat as ThermostatCluster

try:  # zha-quirks >= 2.4
    from zhaquirks.builder import QuirkBuilder, EntityPlatform, EntityType
except ImportError:  # older installs
    from zigpy.quirks.v2 import QuirkBuilder, EntityPlatform, EntityType

import zigpy.types as t

builder = QuirkBuilder("Lagom Control", "LC-HP-ZB1").exposes_feature("thermostat_fan_only_hvac")

try:
    from zha.application.platforms.climate import Thermostat
    from zha.application.platforms.climate.const import HVACMode

    class LagomThermostat(Thermostat):
        """Mitsubishi heat pump: every mode the unit supports."""

        @property
        def hvac_modes(self):
            return [
                HVACMode.OFF,
                HVACMode.HEAT_COOL,
                HVACMode.COOL,
                HVACMode.HEAT,
                HVACMode.FAN_ONLY,
                HVACMode.DRY,
            ]

    builder = builder.replaces_entity(
        Thermostat, LagomThermostat, endpoint_id=1, cluster_id=ThermostatCluster.cluster_id
    )
except Exception:  # noqa: BLE001  ZHA internals moved: fall back to a mode select
    class LagomSystemMode(t.enum8):
        Off = 0x00
        Auto = 0x01
        Cool = 0x03
        Heat = 0x04
        Fan_only = 0x07
        Dry = 0x08

    builder = builder.enum(
        "system_mode",
        LagomSystemMode,
        ThermostatCluster.cluster_id,
        endpoint_id=1,
        entity_platform=EntityPlatform.SELECT,
        entity_type=EntityType.STANDARD,
        unique_id_suffix="lagom_system_mode",
        translation_key="system_mode",
        fallback_name="Mode",
    )

builder.add_to_registry()
