# Optional extras: Zigbee2MQTT converter and ZHA quirk

You don't need these. The module pairs as a normal Zigbee thermostat, and Zigbee2MQTT and ZHA build the climate entity, sensors, numbers and switches on their own. The catch is that dry, fan only, fan speed and swing end up as separate switches and numbers.

These files put them on the climate card. We're submitting the Zigbee2MQTT one upstream, so you won't need to add it by hand once that's in a release.

## Zigbee2MQTT (2.x)

1. Copy `zigbee2mqtt/lagom_heatpump.mjs` to `<your Z2M data folder>/external_converters/`.
2. Turn on external converters in Z2M's `configuration.yaml`. New installs of 2.11 or later have them off:
   ```yaml
   advanced:
     enable_external_js: true
   ```
3. Restart Zigbee2MQTT. If the module was paired before you added the converter, run Reconfigure on it, or
   remove it and pair it again.

What you get:
- Climate card: off, heat, cool, auto, dry and fan only, with one target temperature (16 to 31 °C, 0.5 steps)
  picked by mode. Fan modes auto, quiet, low, medium, middle and high. Swing off, vertical, horizontal and both.
- Vanes: vertical and horizontal positions as dropdowns with names, so you don't have to remember the numbers.
- Sensors: compressor frequency, outdoor temperature, input power, lifetime energy, runtime and the i-See sensor.
- Room temperature: a number you can send to the unit (0 = use its own sensor). Send it at least every 30 minutes, or
  the unit goes back to its own sensor.

It needs firmware 1.0.6 or newer. We tested it on a real heat pump with 1.0.7.

## ZHA

1. Copy `zha/lagom_heatpump.py` to `/config/custom_zha_quirks/`.
2. In Home Assistant's `configuration.yaml`:
   ```yaml
   zha:
     custom_quirks_path: /config/custom_zha_quirks/
   ```
3. Restart Home Assistant, then reconfigure the device, or remove it and pair it again.

What you get:
- Climate: adds fan only and dry to the climate entity's modes. Stock ZHA offers off, heat_cool, cool and heat.
- Sensors and numbers are unchanged. ZHA already builds them from the names, units and ranges the firmware
  publishes.

In heat_cool (auto) mode ZHA shows a low/high range, but the unit has one target, so it uses the midpoint.

The quirk loads and passes validation against zha 2.5.1 and zha-quirks 2.5.0, but we haven't tried it on a
real setup yet. If you do, open an issue and let us know how it went.
