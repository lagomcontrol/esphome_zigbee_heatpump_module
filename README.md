# Zigbee heat pump ESPHome module (CN105)

> [!WARNING]
> This firmware and its module are not affiliated with, endorsed by, or approved by Mitsubishi Electric. Using them may void any warranties you have with Mitsubishi Electric.
>
> The official Mitsubishi Electric app needs the factory WiFi interface. This module is for local smart home control over Zigbee only and is not intended to provide OEM functionality.

ESPHome firmware for a Zigbee heat pump module that plugs into the CN105 port of Mitsubishi Electric indoor units. It's a local alternative to the official WiFi interface (MAC-578IF2-E) and fits the same holder in the indoor unit.

The module joins your Zigbee network as a standard thermostat, so stock Zigbee2MQTT and ZHA set it up on their own. One generic image runs on every unit, and there is nothing to configure per site.

Buy the module ready to plug in:
https://lagomcontrol.com.au/product/zigbee-heat-pump-module/

## Overview

This project is an ESPHome based Zigbee module for Mitsubishi Electric heat pumps with a CN105 port:
  - Native Zigbee thermostat: off / heat / cool / auto, heating and cooling setpoints, running state
  - Fan modes on the standard climate card, plus an exact fan speed control
  - Dry and Fan Only modes
  - Vane, swing and horizontal vane control
  - Firmware updates over Zigbee
  - Live power, energy, outdoor temperature, compressor frequency and runtime
  - Remote room temperature input, so a better-placed sensor can drive the unit
  - Full bidirectional sync: changes from the IR remote report straight back to your smart home
  - Joins as a Zigbee router (mains powered), so it strengthens your mesh

## Hardware
  - ESP32-H2 Super Mini (esp32-h2-devkitm-1, 4 MB)
  - Custom adaptor PCB
  - CN105 cable: 5-core cable with a JST PA 5-pin plug (PAP-05V-S) for the heat pump's CN105 port and a 5-pin JST plug for the adaptor PCB

## Features
- ### Climate (endpoint 1, thermostat and fan control)
  - Modes: off, heat, cool, auto
  - Separate heating and cooling setpoints (16 to 31 °C)
  - Running state
  - Fan: low / medium / high / auto
- ### Sensors
  - Compressor Frequency (Hz)
  - Outside Air Temperature (°C)
  - Input Power (W)
  - Energy Usage (kWh)
  - Runtime Hours
  - i-See Sensor
- ### Controls
  - Remote temperature (0 to 40 °C, 0 = use the unit's own sensor)
  - Vertical Vane Position, Swing Mode, Horizontal Vane
  - Fan Speed (auto, quiet, low, medium, middle, high)
  - Dry Mode and Fan Only Mode switches
  - Night Mode switch, on units that have it

## Optional extras

Everything works in stock Zigbee2MQTT and ZHA. Out of the box, dry, fan only, fan speed and swing show up as separate switches and numbers. To put them on the climate card itself, add the optional Zigbee2MQTT converter or ZHA quirk in [`integrations/`](integrations/). We're submitting the Zigbee2MQTT definition upstream, so a future Zigbee2MQTT release won't need the converter.

## Flashing

Download the factory image from [Releases](../../releases) and flash it at offset `0x0`:

```bash
esptool --chip esp32h2 -p /dev/ttyACM0 -b 921600 write-flash --erase-all 0x0 heatpump_zigbee_factory_1.1.1.bin
```

`--erase-all` wipes any previous Zigbee network keys, so the module pairs fresh. Leave it out to update a paired module and keep it on its network.

To build it yourself, use ESPHome 2026.11.1 or newer:

```bash
esphome compile lagom-heatpump-zigbee.yaml
```

The patched components in `components/` are loaded locally by the YAML. The CN105 component is pulled from GitHub at a pinned commit.

## Updating over Zigbee

Firmware 1.1.0 and newer can be updated from Zigbee2MQTT. Modules on 1.0.x need one USB flash first (see Flashing), then an Interview in Zigbee2MQTT.

Add this to Zigbee2MQTT's `configuration.yaml` once and restart it:

```yaml
ota:
  zigbee_ota_override_index_location: https://github.com/lagomcontrol/esphome_zigbee_heatpump_module/releases/latest/download/index.json
```

New versions then show up on Zigbee2MQTT's OTA page. The module asks for updates once a day, or click Check. At Zigbee2MQTT's default speed an update takes about an hour, and the heat pump keeps working while it downloads.

The module checks the whole image before switching to it. If the new firmware doesn't stay up and on the network for a minute, the module goes back to the previous version the next time it restarts.

## Pairing

1. Open permit join in Zigbee2MQTT or ZHA.
2. Plug the module into the heat pump. A factory-new module searches for an open network every 30 seconds until it joins.

To re-pair, hold BOOT for 5 seconds. It leaves the network, clears its Zigbee settings and starts searching again. On the cased module, use a paperclip in the small hole on the front face.

The module only forgets its network when you hold BOOT. If the coordinator goes away (power cut, Zigbee2MQTT down), it keeps its keys and rejoins when the network comes back.

If a module is re-paired and Zigbee2MQTT already knows it, Zigbee2MQTT doesn't set up reporting again, so no state updates come through. Click Reconfigure on the device in Zigbee2MQTT to fix it. After a firmware update, click Interview as well so Zigbee2MQTT picks up the new version.

The device appears as manufacturer `Lagom Control`, model `LC-HP-ZB1`.

## Tested with
  - Zigbee2MQTT 2.14 (stock, no external converter): pairs, interviews and configures with every entity named
  - Real heat pump: all modes, setpoints, fan speeds, vanes and swing, IR remote changes and live power / temperature readings
  - Optional Zigbee2MQTT converter: tested on a real heat pump with firmware 1.0.7
  - Optional ZHA quirk: validated against zha 2.5.1, not yet tested on a live setup

## Known issues
  - Compressor Frequency currently reports 0
  - Night Mode is new in 1.1.1 and has not been verified on a real heat pump yet. On units without a night mode the switch does nothing
  - Firmware 1.0.7 and older could lose its network keys after a long coordinator outage and needed re-pairing. Fixed in 1.0.8
  - ZHA support follows the same standard clusters but hasn't been verified on a live Home Assistant ZHA setup yet

## Technical details

I wanted the heat pump to show up as a normal Zigbee thermostat in stock Zigbee2MQTT and ZHA, without anyone having to install converters or quirks. ESPHome's native Zigbee support doesn't cover climate devices, so this repo carries a patched copy of ESPHome's `zigbee` component. It adds the Thermostat (0x0201) and Fan Control (0x0202) clusters. A small `zigbee_thermostat` component bridges the CN105 climate entity to those clusters in both directions.

- ### Endpoint map
  - 1 → Thermostat + Fan Control (climate)
  - 2 → Compressor Frequency
  - 3 → Outside Air Temperature
  - 4 → Input Power
  - 5 → Energy Usage
  - 6 → Runtime Hours
  - 7 → i-See Sensor
  - 8 → Remote Temperature
  - 9 → Vane Position (0 auto, 1 to 5 top to bottom, 6 swing)
  - 10 → Swing Mode (0 off, 1 vertical, 2 horizontal, 3 both)
  - 11 → Horizontal Vane (0 far left to 4 far right, 5 split, 6 swing, 7 airflow control)
  - 12 → Fan Speed (0 auto, 1 quiet, 2 low, 3 medium, 4 middle, 5 high)
  - 13 → Dry Mode
  - 14 → Fan Only Mode
  - 15 → Night Mode
- ### Setpoints
  - The Zigbee side is a dual-setpoint thermostat; the heat pump has a single target
  - Heat uses the heating setpoint, cool and dry use the cooling setpoint, auto uses the midpoint
  - Changes made with the IR remote update the setpoint for the current mode
- ### Fan mapping
  - The climate card shows the standard Zigbee fan modes, so Quiet reads as low and Middle reads as high
  - The Fan Speed control has the exact setting
- ### Changes to ESPHome's `zigbee` component (marked `LAGOM PATCH`)
  - Thermostat and Fan Control clusters, with attribute reporting enabled before registration
  - Endpoints created in numeric order, so the thermostat is the device's first endpoint
  - APS binding table raised to 48, as Z2M / ZHA bind about 15 clusters
  - Steering retry backoff cut to 30 s
  - Routers ignore parent link failures instead of leaving the network to rejoin (that logic is meant for end devices)
  - A leave the module did not ask for reboots it and keeps its network keys. Only the BOOT hold wipes them
  - NaN readings skipped, as stock Zigbee2MQTT rejects them
  - OTA Upgrade client cluster, used by `components/zigbee_ota`
- ### Remote temperature
  - Resend at least every 30 minutes, or the unit falls back to its own sensor

## License

The files in `components/zigbee/` are a modified copy of ESPHome's `zigbee` component. ESPHome's C++ runtime is licensed under GPLv3 and its Python code under MIT; those licenses carry over to the modified files. The CN105 component used by this firmware is BSD-2-Clause.

## Credits

CN105 protocol and ESPHome climate component:
- https://github.com/echavet/MitsubishiCN105ESPHome
- https://github.com/SwiCago/HeatPump

ESPHome and its Zigbee component:
- https://github.com/esphome/esphome
