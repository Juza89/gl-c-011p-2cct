// Zigbee2MQTT external converter for the GL-C-011P custom firmware in 2xCCT mode.
// Copy to <z2m data>/external_converters/ and restart Zigbee2MQTT.
// The other modes keep the stock model IDs (GL-C-008P/007P/003P/006P/009P) and use Z2M's built-in support.
//
// Endpoint 11 = lower strip (R = warm, G = cool), endpoint 12 = upper strip (C = cool, W = warm).
import * as m from 'zigbee-herdsman-converters/lib/modernExtend';

export default {
    zigbeeModel: ['GL-C-011P-2CCT'],
    model: 'GL-C-011P-2CCT',
    vendor: 'Gledopto',
    description: 'GL-C-011P with custom firmware: two independent CCT lights',
    extend: [
        m.deviceEndpoints({endpoints: {lower: 11, upper: 12}}),
        m.light({
            endpointNames: ['lower', 'upper'],
            colorTemp: {range: [153, 500]},
            powerOnBehavior: true,
            configureReporting: true,
        }),
        // Default fade per strip (Level cluster OnOffTransitionTime, 1/10 s): minimum fade for on/off,
        // brightness and colour temperature changes.
        m.numeric({
            name: 'transition_time',
            cluster: 'genLevelCtrl',
            attribute: 'onOffTransitionTime',
            endpointNames: ['lower', 'upper'],
            description: 'Minimum fade time for on/off, brightness and colour temperature changes',
            unit: 's',
            scale: 10,
            valueMin: 0,
            valueMax: 25.5,
            valueStep: 0.1,
            entityCategory: 'config',
        }),
        // Controller settings (custom attributes on the Basic cluster, endpoint 11).
        m.enumLookup({
            name: 'pwm_frequency',
            cluster: 'genBasic',
            attribute: {ID: 0xf000, type: 0x30},
            lookup: {'600 Hz': 0, '800 Hz': 1, '1000 Hz': 2, '2000 Hz': 3, '4000 Hz': 4, '8000 Hz': 5},
            description: 'PWM frequency of all outputs',
            entityCategory: 'config',
        }),
        m.numeric({
            name: 'gamma',
            cluster: 'genBasic',
            attribute: {ID: 0xf001, type: 0x20},
            description: 'Brightness curve: 1.0 = linear, 2.2 = perceptual',
            scale: 10,
            valueMin: 1.0,
            valueMax: 3.0,
            valueStep: 0.1,
            entityCategory: 'config',
        }),
    ],
    meta: {multiEndpoint: true},
    ota: true,
};
