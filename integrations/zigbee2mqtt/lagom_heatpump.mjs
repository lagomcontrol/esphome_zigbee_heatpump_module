// Zigbee2MQTT definition: Lagom Control heat pump module (LC-HP-ZB1), firmware >= 1.0.6
// Interim external converter: copy to <z2m data dir>/external_converters/ and restart Z2M
// (Z2M 2.11+: `advanced: enable_external_js: true`). The same definition is being upstreamed.
//
// Without it, stock Z2M auto-generates a working device (thermostat + separate numbers/switches).
// This puts everything on the HA climate card: off/heat/cool/auto/dry/fan_only, one target temperature,
// fan auto/quiet/low/medium/middle/high, swing off/vertical/horizontal/both.
//
// Firmware endpoints: 1 thermostat (+ fan control), 2 compressor Hz, 3 outdoor temp, 4 input power,
// 5 energy, 6 runtime, 7 i-see, 8 remote temperature, 9 vertical vane, 10 swing mode,
// 11 horizontal vane, 12 fan speed, 13 dry switch, 14 fan-only switch, 15 night mode (firmware >= 1.1.0).
import * as m from 'zigbee-herdsman-converters/lib/modernExtend';
import * as fz from 'zigbee-herdsman-converters/converters/fromZigbee';
import * as tz from 'zigbee-herdsman-converters/converters/toZigbee';
import * as exposes from 'zigbee-herdsman-converters/lib/exposes';

const e = exposes.presets;
const ea = exposes.access;

const MIN_SP = 16;
const MAX_SP = 31;
const FAN = ['auto', 'quiet', 'low', 'medium', 'middle', 'high']; // EP12 presentValue = index
const SWING = ['off', 'vertical', 'horizontal', 'both']; // EP10
const VANE_V = ['auto', 'highest', 'high', 'middle', 'low', 'lowest', 'swing']; // EP9
const VANE_H = ['far_left', 'left', 'center', 'right', 'far_right', 'split', 'swing', 'airflow_control']; // EP11
const NIGHT_EP = 15; // binary output, firmware >= 1.1.0 only
const OUTPUTS = {9: ['vane_vertical', VANE_V], 10: ['swing_mode', SWING], 11: ['vane_horizontal', VANE_H], 12: ['fan_mode', FAN]};

// The unit has one target. The firmware keeps a heating and a cooling setpoint (standard ZCL) and parks the
// unused one at the end of the range, so the card shows one "target" picked by mode.
const activeSetpoint = (mode, heat, cool) => {
    if (heat === undefined || cool === undefined) return undefined;
    if (mode === 'heat') return heat;
    if (mode === 'cool' || mode === 'dry') return cool;
    if (mode === 'auto') return Math.round(heat + cool) / 2; // nearest 0.5, as the firmware does
    return undefined; // off / fan_only: no target
};

const fzLagom = {
    target: {
        cluster: 'hvacThermostat',
        type: ['attributeReport', 'readResponse'],
        convert: (model, msg, publish, options, meta) => {
            const d = msg.data;
            if (d.occupiedHeatingSetpoint === undefined && d.occupiedCoolingSetpoint === undefined && d.systemMode === undefined) return;
            const modes = {0: 'off', 1: 'auto', 3: 'cool', 4: 'heat', 7: 'fan_only', 8: 'dry'};
            const mode = d.systemMode !== undefined ? modes[d.systemMode] : meta.state.system_mode;
            const heat = d.occupiedHeatingSetpoint !== undefined ? d.occupiedHeatingSetpoint / 100 : meta.state.occupied_heating_setpoint;
            const cool = d.occupiedCoolingSetpoint !== undefined ? d.occupiedCoolingSetpoint / 100 : meta.state.occupied_cooling_setpoint;
            const target = activeSetpoint(mode, heat, cool);
            if (target === undefined) return;
            // A mode report can arrive before the new mode's setpoint; the stored value may still be the one the
            // firmware parked at the range end for the previous mode. Wait for the setpoint report in that case.
            const fresh = mode === 'heat' ? d.occupiedHeatingSetpoint !== undefined : mode === 'auto' || d.occupiedCoolingSetpoint !== undefined;
            if (!fresh && (target <= MIN_SP || target >= MAX_SP)) return;
            return {current_heating_setpoint: target};
        },
    },
    outputs: {
        cluster: 'genAnalogOutput',
        type: ['attributeReport', 'readResponse'],
        convert: (model, msg) => {
            const o = OUTPUTS[msg.endpoint.ID];
            if (!o || msg.data.presentValue === undefined) return;
            const label = o[1][Math.round(msg.data.presentValue)];
            if (label !== undefined) return {[o[0]]: label};
        },
    },
    night: {
        cluster: 'genBinaryOutput',
        type: ['attributeReport', 'readResponse'],
        convert: (model, msg) => {
            if (msg.endpoint.ID !== NIGHT_EP || msg.data.presentValue === undefined) return;
            return {night_mode: msg.data.presentValue ? 'ON' : 'OFF'};
        },
    },
};

const tzLagom = {
    target: {
        key: ['current_heating_setpoint'],
        convertSet: async (entity, key, value, meta) => {
            const t = Math.min(MAX_SP, Math.max(MIN_SP, Math.round(Number(value) * 2) / 2));
            const ep = meta.device.getEndpoint(1);
            const mode = meta.state.system_mode;
            if (mode === 'cool' || mode === 'dry') {
                await ep.write('hvacThermostat', {occupiedCoolingSetpoint: Math.round(t * 100)});
            } else if (mode === 'auto') {
                // Keep the band (heat <= cool) valid at every step: move the edge in the direction of travel first.
                const heat = Math.max(MIN_SP, t - 1);
                const cool = Math.min(MAX_SP, t + 1);
                const curHeat = meta.state.occupied_heating_setpoint ?? heat;
                const writes = [
                    ['occupiedCoolingSetpoint', cool],
                    ['occupiedHeatingSetpoint', heat],
                ];
                if (heat < curHeat) writes.reverse();
                for (const [attr, v] of writes) await ep.write('hvacThermostat', {[attr]: Math.round(v * 100)});
            } else {
                // heat, or off / fan_only: store as the heating setpoint (applies when heat is selected)
                await ep.write('hvacThermostat', {occupiedHeatingSetpoint: Math.round(t * 100)});
            }
            return {state: {current_heating_setpoint: t}};
        },
        convertGet: async (entity, key, meta) => {
            await meta.device.getEndpoint(1).read('hvacThermostat', ['occupiedHeatingSetpoint', 'occupiedCoolingSetpoint', 'systemMode']);
        },
    },
    outputs: {
        key: ['swing_mode', 'vane_vertical', 'vane_horizontal', 'fan_mode'],
        convertSet: async (entity, key, value, meta) => {
            const id = Number(Object.keys(OUTPUTS).find((k) => OUTPUTS[k][0] === key));
            const idx = OUTPUTS[id][1].indexOf(value);
            if (idx < 0) throw new Error(`${key} must be one of ${OUTPUTS[id][1].join(', ')}`);
            await meta.device.getEndpoint(id).write('genAnalogOutput', {presentValue: idx});
            return {state: {[key]: value}};
        },
        convertGet: async (entity, key, meta) => {
            const id = Number(Object.keys(OUTPUTS).find((k) => OUTPUTS[k][0] === key));
            await meta.device.getEndpoint(id).read('genAnalogOutput', ['presentValue']);
        },
    },
    night: {
        key: ['night_mode'],
        convertSet: async (entity, key, value, meta) => {
            const ep = meta.device.getEndpoint(NIGHT_EP);
            if (!ep) throw new Error('Night mode needs module firmware 1.1.0 or later (re-interview after updating)');
            const v = String(value).toUpperCase();
            if (v !== 'ON' && v !== 'OFF') throw new Error('night_mode must be ON or OFF');
            await ep.write('genBinaryOutput', {presentValue: v === 'ON' ? 1 : 0});
            return {state: {night_mode: v}};
        },
        convertGet: async (entity, key, meta) => {
            await meta.device.getEndpoint(NIGHT_EP)?.read('genBinaryOutput', ['presentValue']);
        },
    },
};

const analogIn = (name, endpoint, unit, description, precision = 1, change = 1) =>
    m.numeric({
        name,
        cluster: 'genAnalogInput',
        attribute: 'presentValue',
        endpointNames: [endpoint],
        unit,
        precision,
        access: 'STATE_GET',
        reporting: {min: '10_SECONDS', max: '5_MINUTES', change},
        description,
    });

export default {
    zigbeeModel: ['LC-HP-ZB1'],
    model: 'LC-HP-ZB1',
    vendor: 'Lagom Control',
    description: 'Heat pump module (Mitsubishi CN105)',
    ota: true, // firmware >= 1.1.0
    fromZigbee: [fz.thermostat, fzLagom.target, fzLagom.outputs, fzLagom.night],
    toZigbee: [tz.thermostat_system_mode, tz.thermostat_local_temperature, tz.thermostat_running_state, tzLagom.target, tzLagom.outputs, tzLagom.night],
    exposes: [
        e
            .climate()
            .withLocalTemperature(ea.STATE_GET)
            .withSetpoint('current_heating_setpoint', MIN_SP, MAX_SP, 0.5)
            .withSystemMode(['off', 'heat', 'cool', 'auto', 'dry', 'fan_only'])
            .withRunningState(['idle', 'heat', 'cool', 'fan_only'])
            .withFanMode(FAN)
            .withSwingMode(SWING),
        e.enum('vane_vertical', ea.ALL, VANE_V).withDescription('Vertical vane position'),
        e.enum('vane_horizontal', ea.ALL, VANE_H).withDescription('Horizontal vane position'),
        e.binary('night_mode', ea.ALL, 'ON', 'OFF').withDescription("The unit's night mode (firmware 1.1.0+, models that support it)"),
    ],
    configure: async (device, coordinatorEndpoint) => {
        const ep1 = device.getEndpoint(1);
        await ep1.bind('hvacThermostat', coordinatorEndpoint);
        await ep1.configureReporting('hvacThermostat', [
            {attribute: 'localTemp', minimumReportInterval: 10, maximumReportInterval: 3600, reportableChange: 10},
            {attribute: 'occupiedHeatingSetpoint', minimumReportInterval: 0, maximumReportInterval: 3600, reportableChange: 10},
            {attribute: 'occupiedCoolingSetpoint', minimumReportInterval: 0, maximumReportInterval: 3600, reportableChange: 10},
            {attribute: 'systemMode', minimumReportInterval: 0, maximumReportInterval: 3600, reportableChange: 0},
            {attribute: 'runningState', minimumReportInterval: 0, maximumReportInterval: 3600, reportableChange: 0},
        ]);
        for (const id of [9, 10, 11, 12]) {
            const ep = device.getEndpoint(id);
            await ep.bind('genAnalogOutput', coordinatorEndpoint);
            await ep.configureReporting('genAnalogOutput', [
                {attribute: 'presentValue', minimumReportInterval: 0, maximumReportInterval: 3600, reportableChange: 1},
            ]);
            await ep.read('genAnalogOutput', ['presentValue']);
        }
        const night = device.getEndpoint(NIGHT_EP);
        if (night) {
            await night.bind('genBinaryOutput', coordinatorEndpoint);
            await night.configureReporting('genBinaryOutput', [
                {attribute: 'presentValue', minimumReportInterval: 0, maximumReportInterval: 3600, reportableChange: 0},
            ]);
            await night.read('genBinaryOutput', ['presentValue']);
        }
        await ep1.read('hvacThermostat', ['localTemp', 'occupiedHeatingSetpoint', 'occupiedCoolingSetpoint', 'systemMode', 'runningState']);
    },
    extend: [
        m.deviceEndpoints({
            endpoints: {compressor: 2, outdoor: 3, input: 4, total: 5, hours: 6, sensor: 7, override: 8},
            multiEndpointSkip: ['local_temperature', 'occupied_heating_setpoint', 'occupied_cooling_setpoint', 'system_mode', 'running_state'],
        }),
        analogIn('frequency', 'compressor', 'Hz', 'Compressor frequency', 0, 1),
        analogIn('temperature', 'outdoor', '°C', 'Outdoor unit air temperature', 1, 0.5),
        analogIn('power', 'input', 'W', 'Input power', 0, 10),
        analogIn('energy', 'total', 'kWh', 'Energy used', 2, 0.01),
        analogIn('runtime', 'hours', 'h', 'Compressor runtime', 1, 0.1),
        m.binary({
            name: 'isee',
            cluster: 'genBinaryInput',
            attribute: 'presentValue',
            endpointName: 'sensor',
            valueOn: [true, 1],
            valueOff: [false, 0],
            access: 'STATE_GET',
            reporting: {min: 'MIN', max: '1_HOUR', change: 0},
            description: 'i-see sensor present',
        }),
        m.numeric({
            name: 'room_temperature',
            cluster: 'genAnalogOutput',
            attribute: 'presentValue',
            endpointNames: ['override'],
            unit: '°C',
            valueMin: 0,
            valueMax: 40,
            valueStep: 0.5,
            precision: 1,
            access: 'ALL',
            reporting: {min: 'MIN', max: '1_HOUR', change: 0.1},
            description: 'Room temperature fed to the unit (0 = use its own sensor). Resend at least every 30 min.',
        }),
    ],
};
