# Optional extras: Zigbee2MQTT converter and ZHA quirk

**You don't need these.** The module looks like a standard Zigbee thermostat, so stock Zigbee2MQTT and ZHA build a
working climate entity, sensors, numbers and switches with no extra files. Out of the box, dry, fan only, fan speed
and swing show up as separate switches and numbers.

These files put those controls on the climate card itself. We're submitting the Zigbee2MQTT definition upstream, so
once it's accepted a future Zigbee2MQTT release will include it and you won't need the converter.

## Zigbee2MQTT (2.x)

1. Copy `zigbee2mqtt/lagom_heatpump.mjs` to `<your Z2M data folder>/external_converters/`.
2. Make sure external converters are enabled in Z2M's `configuration.yaml` (new installs of 2.11+ default to off):
   ```yaml
   advanced:
     enable_external_js: true
   ```
3. Restart Zigbee2MQTT. If the module was paired before you added the converter, run **Reconfigure** on it, or
   remove it and pair it again.

What changes:
- **Climate card:** off, heat, cool, auto, dry and fan only, with one target temperature (16 to 31 °C, 0.5 steps)
  picked by mode. Fan modes auto, quiet, low, medium, middle and high. Swing off, vertical, horizontal and both.
- **Vanes:** vertical and horizontal vane positions as named dropdowns instead of numbers.
- **Sensors:** compressor frequency, outdoor temperature, input power, energy, runtime and the i-See sensor.
- **Room temperature:** a writable value fed to the unit (0 = use the unit's own sensor). Resend it at least every
  30 minutes, or the unit falls back to its own sensor.

Needs firmware 1.0.6 or newer. Tested on a real heat pump with firmware 1.0.7.

## ZHA

1. Copy `zha/lagom_heatpump.py` to `/config/custom_zha_quirks/`.
2. In Home Assistant's `configuration.yaml`:
   ```yaml
   zha:
     custom_quirks_path: /config/custom_zha_quirks/
   ```
3. Restart Home Assistant, then reconfigure the device, or remove it and pair it again.

What changes:
- **Climate:** adds fan only and dry to the climate entity's modes. Without the quirk, ZHA offers off, heat_cool,
  cool and heat.
- Sensors and numbers are unchanged. ZHA already builds them from the names, units and ranges the firmware
  publishes.

In heat_cool (auto) mode ZHA shows a low/high range, but the unit has one target, so it uses the midpoint.

The quirk loads and validates against zha 2.5.1 and zha-quirks 2.5.0. It hasn't been tested on a live ZHA setup
yet. If you try it, please open an issue with how it went.
