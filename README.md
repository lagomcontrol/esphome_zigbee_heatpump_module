# Zigbee heat pump ESPHome module (CN105)

> [!WARNING]
> This firmware and its module are not affiliated with, endorsed by, or approved by Mitsubishi Electric. Using them may void any warranties you have with Mitsubishi Electric.
>
> The official Mitsubishi Electric app needs the factory WiFi interface. This module is for local smart home control over Zigbee only and is not intended to provide OEM functionality.

This is the ESPHome firmware for our Zigbee heat pump module. It's compatible with Mitsubishi Electric heat pumps that have a CN105 port. The module plugs into that port on the indoor unit and joins your Zigbee network as a normal thermostat, so Zigbee2MQTT and ZHA already know what to do with it.

If you'd rather not build one, you can buy it ready to plug in:
https://lagomcontrol.com.au/product/heat-pump-module-cn105/

We make a [WiFi version](https://github.com/lagomcontrol/esphome_wifi_heatpump_module) as well.

## Features
- Thermostat with off, heat, cool and auto, and separate heating and cooling setpoints (16 to 31 °C)
- Fan speed: auto, quiet, low, medium, middle, high
- Dry and fan only modes
- Vertical and horizontal vane position, and swing
- Outside temperature, input power, energy use, runtime hours, compressor frequency and i-See sensor, on units that report them
- Room temperature from another sensor (0 to 40 °C, where 0 means use the unit's own)
- Firmware updates over Zigbee

Changes made with the remote show up in Home Assistant. The module is always powered, so it's also a Zigbee router for your other devices.

## Hardware
- ESP32-H2 Super Mini (esp32-h2-devkitm-1, 4 MB)
- Custom adaptor PCB
- CN105 cable: 5-core cable with a JST PA 5-pin plug (PAP-05V-S) for the heat pump's CN105 port and a 5-pin JST plug for the adaptor PCB

## Optional extras
It works in plain Zigbee2MQTT and ZHA, but dry, fan only, fan speed and swing show up as separate switches and numbers. If you want them on the climate card, add the Zigbee2MQTT converter or ZHA quirk from [`integrations/`](integrations/). We're submitting the Zigbee2MQTT one upstream, so you won't need to add it by hand once that's in a release.

## Flashing

Download the factory image from [Releases](../../releases) and flash it at offset `0x0`:

```bash
esptool --chip esp32h2 -p /dev/ttyACM0 -b 921600 write-flash --erase-all 0x0 heatpump_zigbee_factory_1.1.4.bin
```

`--erase-all` wipes any old Zigbee network keys, so the module pairs fresh. Leave it out if you're updating a paired module and want it to stay on its network.

To build it yourself, use ESPHome 2026.11.1 or newer:

```bash
esphome compile lagom-heatpump-zigbee.yaml
```

The YAML loads the patched components from `components/` and pulls the CN105 component from GitHub at a pinned commit.

## Updating over Zigbee

Zigbee2MQTT can update modules on firmware 1.1.0 or newer. If yours is on 1.0.x, flash it over USB once first (see Flashing), then run an Interview in Zigbee2MQTT.

Add this to Zigbee2MQTT's `configuration.yaml` once and restart it:

```yaml
ota:
  zigbee_ota_override_index_location: https://raw.githubusercontent.com/lagomcontrol/zigbee-ota/main/index.json
```

This address covers all our Zigbee modules. If you set up updates with the older address from this repo's releases, that still works and you don't need to change it.

New versions then show up on Zigbee2MQTT's OTA page. The module checks once a day, or you can click Check. An update takes about an hour at Zigbee2MQTT's default speed, and the heat pump keeps running while it downloads.

The module checks the whole image before it switches over. If the new firmware can't stay up and on the network for a minute, the module goes back to the old version the next time it restarts.

## Pairing

1. Open permit join in Zigbee2MQTT or ZHA.
2. Turn off power to the heat pump, plug the module into the CN105 port and turn the power back on. A new module looks for an open network every 30 seconds until it finds one.

To pair it again, hold BOOT for 5 seconds. It leaves the network, clears its Zigbee settings and starts looking. If yours is in a case, use a paperclip in the small hole on the front.

Holding BOOT is the only thing that makes it forget its network. If your coordinator goes down for a while, the module rejoins when it's back.

If you pair a module again and Zigbee2MQTT already knows it, the readings can stop updating, because Zigbee2MQTT doesn't set up reporting a second time. Click Reconfigure on the device to fix it. From 1.1.4 the module sends power, energy, runtime and outside temperature on its own, so those keep updating either way. After a firmware update, click Interview too so Zigbee2MQTT picks up the new version.

It shows up as manufacturer `Lagom Control`, model `LC-HP-ZB1`.

## Tested with
We run this on an MSZ-AP71VGKD2 with Zigbee2MQTT. The modes, setpoints, fan speeds, vanes, swing, remote changes and live readings all work on it. Pairing was tested on Zigbee2MQTT 2.14 without the converter, and the converter was tested with firmware 1.0.7.

ZHA is less certain. The quirk loads and passes validation against zha 2.5.1, but we haven't tried it on a real setup yet. If you do, open an issue and let us know how it went.

## Known issues
- Compressor Frequency reads 0 on our unit
- On 1.1.2 and older, energy could read 0 for a few seconds after the module restarted, and Home Assistant counted the jump back up as usage. That's fixed in 1.1.4. You can correct old spikes in Home Assistant under Developer Tools > Statistics
- Firmware 1.0.7 and older could lose its network keys after a long coordinator outage and had to be paired again. That's fixed in 1.0.8

## Technical details

I wanted the heat pump to show up as a normal Zigbee thermostat in Zigbee2MQTT and ZHA, without anyone having to install converters or quirks. ESPHome's Zigbee support doesn't cover climate devices, so this repo has a patched copy of its `zigbee` component with the Thermostat (0x0201) and Fan Control (0x0202) clusters added. A small `zigbee_thermostat` component passes changes between those clusters and the CN105 climate entity.

### Endpoints

| Endpoint | What it is |
| --- | --- |
| 1 | Thermostat and Fan Control (climate) |
| 2 | Compressor Frequency (Hz) |
| 3 | Outside Air Temperature (°C) |
| 4 | Input Power (W) |
| 5 | Energy Usage (kWh), the lifetime total from the heat pump |
| 6 | Runtime Hours |
| 7 | i-See Sensor |
| 8 | Remote Temperature |
| 9 | Vane Position (0 auto, 1 to 5 top to bottom, 6 swing) |
| 10 | Swing Mode (0 off, 1 vertical, 2 horizontal, 3 both) |
| 11 | Horizontal Vane (0 far left to 4 far right, 5 split, 6 swing, 7 airflow control) |
| 12 | Fan Speed (0 auto, 1 quiet, 2 low, 3 medium, 4 middle, 5 high) |
| 13 | Dry Mode |
| 14 | Fan Only Mode |

### Setpoints
Zigbee thermostats have a heating setpoint and a cooling setpoint, but the heat pump only has one target. Heat uses the heating setpoint, cool and dry use the cooling one, and auto uses the midpoint. If you change the temperature with the remote, the setpoint for the current mode follows.

### Fan speed
The climate card only has the standard Zigbee fan modes, so Quiet reads as low and Middle reads as high. The Fan Speed control has the exact setting.

### Remote temperature
Send it at least every 30 minutes, or the unit goes back to its own sensor.

### Changes to ESPHome's `zigbee` component
They're marked `LAGOM PATCH` in the code.

- Thermostat and Fan Control clusters, with attribute reporting enabled before registration
- Endpoints are created in numeric order, so the thermostat is the device's first endpoint
- The APS binding table is raised to 48, because Zigbee2MQTT and ZHA bind about 15 clusters
- Steering retry backoff is cut to 30 seconds
- Routers ignore parent link failures. The stock code leaves the network and rejoins, which is meant for end devices
- If the module gets a leave it didn't ask for, it reboots and keeps its network keys. Only holding BOOT wipes them
- NaN readings are skipped, because Zigbee2MQTT rejects them
- OTA Upgrade client cluster, used by `components/zigbee_ota`

## License

The files in `components/zigbee/` are a modified copy of ESPHome's `zigbee` component. ESPHome's C++ runtime is licensed under GPLv3 and its Python code under MIT; those licenses carry over to the modified files. The CN105 component used by this firmware is BSD-2-Clause.

## Credits

The CN105 protocol work and the ESPHome climate component are from:
- https://github.com/echavet/MitsubishiCN105ESPHome
- https://github.com/SwiCago/HeatPump

ESPHome and its Zigbee component are from:
- https://github.com/esphome/esphome
