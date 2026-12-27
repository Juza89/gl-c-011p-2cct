// Zigbee2MQTT external converter for the GL-C-011P custom firmware (v12 and later), multi-light modes.
// Copy to <z2m data>/external_converters/ and restart Zigbee2MQTT. Replaces the v11 file of the same name.
//
// Modes with their own model ID (the OPT button cycles the modes, the status LED shows which):
//   GL-C-011P-RGB+CCT  (white LED) ep 11 = colour light on R,G,B; ep 12 = tunable white on C,W. Both can be on.
//   GL-C-011P-5DIM     (red LED)   ep 11..15 = one dimmable light per output: R, G, B, C, W.
//   GL-C-011P-2CCT     (pink LED)  ep 11 = lower strip (R = warm, G = cool), ep 12 = upper strip (C = cool, W = warm).
// The other modes keep the stock model IDs (GL-C-007P/003P/006P) and use Z2M's built-in support.
import * as m from 'zigbee-herdsman-converters/lib/modernExtend';

// Default fade per light (Level cluster OnOffTransitionTime, 1/10 s): minimum fade for on/off,
// brightness and colour changes.
const transitionTime = (endpointNames) =>
    m.numeric({
        name: 'transition_time',
        cluster: 'genLevelCtrl',
        attribute: 'onOffTransitionTime',
        endpointNames,
        description: 'Minimum fade time for on/off, brightness and colour changes',
        unit: 's',
        scale: 10,
        valueMin: 0,
        valueMax: 25.5,
        valueStep: 0.1,
        entityCategory: 'config',
    });

// Controller settings (custom attributes on the Basic cluster, endpoint 11).
const controllerSettings = () => [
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
    m.numeric({
        name: 'stack_free',
        cluster: 'genBasic',
        attribute: {ID: 0xf002, type: 0x21},
        description: 'Firmware health: RAM never used by the stack since start-up (v12 and later)',
        unit: 'B',
        access: 'STATE_GET',
        entityCategory: 'diagnostic',
    }),
];

const common = {
    vendor: 'Gledopto',
    meta: {multiEndpoint: true},
    ota: true,
};

export default [
    {
        ...common,
        zigbeeModel: ['GL-C-011P-2CCT'],
        model: 'GL-C-011P-2CCT',
        description: 'GL-C-011P with custom firmware: two independent CCT lights',
        extend: [
            m.deviceEndpoints({endpoints: {lower: 11, upper: 12}}),
            m.light({
                endpointNames: ['lower', 'upper'],
                colorTemp: {range: [153, 500]},
                powerOnBehavior: true,
                configureReporting: true,
            }),
            transitionTime(['lower', 'upper']),
            ...controllerSettings(),
        ],
    },
    {
        ...common,
        zigbeeModel: ['GL-C-011P-RGB+CCT'],
        model: 'GL-C-011P-RGB+CCT',
        description: 'GL-C-011P with custom firmware: RGB light and CCT light, usable at the same time',
        extend: [
            m.deviceEndpoints({endpoints: {rgb: 11, cct: 12}}),
            m.light({endpointNames: ['rgb'], color: {modes: ['xy', 'hs']}, powerOnBehavior: true}),
            m.light({endpointNames: ['cct'], colorTemp: {range: [153, 500]}, powerOnBehavior: true}),
            transitionTime(['rgb', 'cct']),
            ...controllerSettings(),
        ],
        // Reporting per endpoint, only for what each light has (keeps the controller's tables small).
        configure: async (device, coordinatorEndpoint) => {
            const rgb = device.getEndpoint(11);
            const cct = device.getEndpoint(12);
            const onOff = [{attribute: 'onOff', min: 'MIN', max: 'MAX', change: 1}];
            const level = [{attribute: 'currentLevel', min: '5_SECONDS', max: 'MAX', change: 1}];
            for (const ep of [rgb, cct]) {
                await m.setupAttributes(ep, coordinatorEndpoint, 'genOnOff', onOff);
                await m.setupAttributes(ep, coordinatorEndpoint, 'genLevelCtrl', level);
            }
            await m.setupAttributes(rgb, coordinatorEndpoint, 'lightingColorCtrl', [
                {attribute: 'currentX', min: '10_SECONDS', max: 'MAX', change: 1},
                {attribute: 'currentY', min: '10_SECONDS', max: 'MAX', change: 1},
                {attribute: 'currentHue', min: '10_SECONDS', max: 'MAX', change: 1},
                {attribute: 'currentSaturation', min: '10_SECONDS', max: 'MAX', change: 1},
            ]);
            await m.setupAttributes(cct, coordinatorEndpoint, 'lightingColorCtrl', [
                {attribute: 'colorTemperature', min: '10_SECONDS', max: 'MAX', change: 1},
            ]);
        },
    },
    {
        ...common,
        zigbeeModel: ['GL-C-011P-5DIM'],
        model: 'GL-C-011P-5DIM',
        description: 'GL-C-011P with custom firmware: five independent dimmable lights (R, G, B, C, W outputs)',
        extend: [
            m.deviceEndpoints({endpoints: {r: 11, g: 12, b: 13, c: 14, w: 15}}),
            m.light({endpointNames: ['r', 'g', 'b', 'c', 'w'], powerOnBehavior: true, configureReporting: true}),
            transitionTime(['r', 'g', 'b', 'c', 'w']),
            ...controllerSettings(),
        ],
    },
];
