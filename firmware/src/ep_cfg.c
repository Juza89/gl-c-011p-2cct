/********************************************************************************************************
 * @file    ep_cfg.c
 *
 * @brief   Endpoints, attribute tables, persistent settings for the GL-C-011P custom firmware.
 *******************************************************************************************************/
#include "app.h"

#define R__     ACCESS_CONTROL_READ
#define RW_     (ACCESS_CONTROL_READ | ACCESS_CONTROL_WRITE)
#define R_P     (ACCESS_CONTROL_READ | ACCESS_CONTROL_REPORTABLE)

#define CAT_(a, b)  a##b
#define CAT(a, b)   CAT_(a, b)

light_ep_t g_eps[MAX_EPS];
u8 g_numEps = 1;
dev_cfg_t g_cfg;
bool g_attrsDirty = FALSE;

/* ------------------------------------------------------------------------------------------------
 * Basic cluster (endpoint 11 only)
 */
typedef struct {
    u8 zclVersion;
    u8 appVersion;
    u8 stackVersion;
    u8 hwVersion;
    u8 manuName[ZCL_BASIC_MAX_LENGTH];
    u8 modelId[ZCL_BASIC_MAX_LENGTH];
    u8 swBuildId[ZCL_BASIC_MAX_LENGTH];
    u8 powerSource;
    u8 deviceEnable;
} app_basicAttr_t;

/* The stock model IDs are kept for the stock modes, so Zigbee2MQTT's built-in Gledopto support
 * keeps working there. 2xCCT is new and gets its own model ID (external converter). */
const char *g_modeModelId[MODE_NUM] = {
    "GL-C-008P",        /* RGBCCT */
    "GL-C-007P",        /* RGBW */
    "GL-C-003P",        /* RGB */
    "GL-C-006P",        /* CCT */
    "GL-C-009P",        /* Dimmer */
    "GL-C-011P-2CCT",   /* 2xCCT */
};

static app_basicAttr_t g_basic = {
    .zclVersion   = 0x03,
    .appVersion   = APP_RELEASE,
    .stackVersion = 0x02,
    .hwVersion    = 0x01,
    .manuName     = {8, 'G', 'L', 'E', 'D', 'O', 'P', 'T', 'O'},
    .swBuildId    = {9, 'c', 'u', 's', 't', 'o', 'm', '-', '0', '1'},
    .powerSource  = POWER_SOURCE_DC,          /* 12-54 V DC supply */
    .deviceEnable = TRUE,
};

static const zclAttrInfo_t basic_tbl[] = {
    { ZCL_ATTRID_BASIC_ZCL_VER,           ZCL_DATA_TYPE_UINT8,    R__, (u8 *)&g_basic.zclVersion },
    { ZCL_ATTRID_BASIC_APP_VER,           ZCL_DATA_TYPE_UINT8,    R__, (u8 *)&g_basic.appVersion },
    { ZCL_ATTRID_BASIC_STACK_VER,         ZCL_DATA_TYPE_UINT8,    R__, (u8 *)&g_basic.stackVersion },
    { ZCL_ATTRID_BASIC_HW_VER,            ZCL_DATA_TYPE_UINT8,    R__, (u8 *)&g_basic.hwVersion },
    { ZCL_ATTRID_BASIC_MFR_NAME,          ZCL_DATA_TYPE_CHAR_STR, R__, (u8 *)g_basic.manuName },
    { ZCL_ATTRID_BASIC_MODEL_ID,          ZCL_DATA_TYPE_CHAR_STR, R__, (u8 *)g_basic.modelId },
    { ZCL_ATTRID_BASIC_POWER_SOURCE,      ZCL_DATA_TYPE_ENUM8,    R__, (u8 *)&g_basic.powerSource },
    { ZCL_ATTRID_BASIC_DEV_ENABLED,       ZCL_DATA_TYPE_BOOLEAN,  RW_, (u8 *)&g_basic.deviceEnable },
    { ZCL_ATTRID_BASIC_SW_BUILD_ID,       ZCL_DATA_TYPE_CHAR_STR, R__, (u8 *)g_basic.swBuildId },
    { ATTRID_GL_PWM_FREQ,                 ZCL_DATA_TYPE_ENUM8,    RW_, (u8 *)&g_cfg.freqIdx },
    { ATTRID_GL_GAMMA,                    ZCL_DATA_TYPE_UINT8,    RW_, (u8 *)&g_cfg.gamma10 },
    { ZCL_ATTRID_GLOBAL_CLUSTER_REVISION, ZCL_DATA_TYPE_UINT16,   R__, (u8 *)&zcl_attr_global_clusterRevision },
};

#define EPN 0
#include "ep_tables.inc"
#undef EPN
#define EPN 1
#include "ep_tables.inc"
#undef EPN

static const zcl_specClusterInfo_t *const g_epClusters[MAX_EPS] = { clusters0, clusters1 };
#define CLUSTERS_PER_EP     ARRAY_SIZE(clusters0)

/* ------------------------------------------------------------------------------------------------
 * Simple descriptors (built at start-up for the stored mode)
 */
static u16 g_inClusters[MAX_EPS][8];
static const u16 g_outClusters[] = { ZCL_CLUSTER_OTA };
af_simple_descriptor_t g_epDesc[MAX_EPS];

static bool mode_hasColor(void)
{
    return g_cfg.mode != MODE_DIMMER;
}

static u16 mode_colorCaps(void)
{
    switch (g_cfg.mode) {
    case MODE_RGBCCT:
    case MODE_RGBW:
        return ZCL_COLOR_CAPABILITIES_BIT_HUE_SATURATION | ZCL_COLOR_CAPABILITIES_BIT_ENHANCED_HUE |
               ZCL_COLOR_CAPABILITIES_BIT_COLOR_LOOP | ZCL_COLOR_CAPABILITIES_BIT_X_Y_ATTRIBUTES |
               ZCL_COLOR_CAPABILITIES_BIT_COLOR_TEMPERATURE;
    case MODE_RGB:
        return ZCL_COLOR_CAPABILITIES_BIT_HUE_SATURATION | ZCL_COLOR_CAPABILITIES_BIT_ENHANCED_HUE |
               ZCL_COLOR_CAPABILITIES_BIT_COLOR_LOOP | ZCL_COLOR_CAPABILITIES_BIT_X_Y_ATTRIBUTES;
    case MODE_CCT:
    case MODE_2CCT:
        return ZCL_COLOR_CAPABILITIES_BIT_COLOR_TEMPERATURE;
    default:
        return 0;
    }
}

static u16 mode_deviceId(void)
{
    switch (g_cfg.mode) {
    case MODE_RGBCCT:
    case MODE_RGBW:     return HA_DEV_EXTENDED_COLOR_LIGHT;
    case MODE_RGB:      return HA_DEV_COLOR_DIMMABLE_LIGHT;
    case MODE_CCT:
    case MODE_2CCT:     return HA_DEV_COLOR_TEMPERATURE_LIGHT;
    default:            return HA_DEV_DIMMABLE_LIGHT;
    }
}

static void ep_attrsDefault(light_ep_t *L)
{
    ep_attrs_t *a = &L->a;

    memset(a, 0, sizeof(*a));
    a->globalSceneControl = TRUE;
    a->onOff        = ZCL_ONOFF_STATUS_ON;
    a->startUpOnOff = ZCL_START_UP_ONOFF_SET_ONOFF_TO_ON;   /* stock default: on after power-up */
    a->curLevel     = ZCL_LEVEL_ATTR_MAX_LEVEL;
    a->minLevel     = ZCL_LEVEL_ATTR_MIN_LEVEL;
    a->maxLevel     = ZCL_LEVEL_ATTR_MAX_LEVEL;
    a->startUpLevel = ZCL_START_UP_CURRENT_LEVEL_TO_PREVIOUS;
    a->colorCaps    = mode_colorCaps();
    if (a->colorCaps & ZCL_COLOR_CAPABILITIES_BIT_COLOR_TEMPERATURE) {
        a->colorMode = ZCL_COLOR_MODE_COLOR_TEMPERATURE_MIREDS;
    } else {
        a->colorMode = ZCL_COLOR_MODE_CURRENT_X_Y;
    }
    a->enhColorMode = a->colorMode;
    a->x            = 0x5000;   /* roughly white (D65 is 0x5048, 0x5555) */
    a->y            = 0x5555;
    a->loopTime     = 0x0019;
    a->loopStartHue = 0x2300;
    a->ctMin        = CT_MIN_MIREDS;
    a->ctMax        = CT_MAX_MIREDS;
    a->ctCoupleMin  = CT_MIN_MIREDS;
    a->ct           = 250;      /* 4000 K */
    a->startUpCt    = ZCL_START_UP_COLOR_TEMPERATURE_MIREDS_TO_PREVIOUS;
}

/* ------------------------------------------------------------------------------------------------
 * Light state kept in NV (ZCL module, erased by a Zigbee factory reset)
 */
typedef struct _attribute_packed_ {
    u8  onOff;
    u8  startUpOnOff;
    u8  level;
    u8  startUpLevel;
    u8  colorMode;
    u8  sat;
    u16 enhHue;
    u16 x;
    u16 y;
    u16 ct;
    u16 startUpCt;
} ep_nv_t;

typedef struct _attribute_packed_ {
    u8 mode;            /* attributes belong to this mode */
    ep_nv_t ep[MAX_EPS];
} light_nv_t;

void ep_attrsSave(void)
{
#if NV_ENABLE
    light_nv_t nv;
    memset(&nv, 0, sizeof(nv));
    nv.mode = g_cfg.mode;
    for (u8 i = 0; i < g_numEps; i++) {
        ep_attrs_t *a = &g_eps[i].a;
        nv.ep[i].onOff        = a->onOff;
        nv.ep[i].startUpOnOff = a->startUpOnOff;
        nv.ep[i].level        = a->curLevel;
        nv.ep[i].startUpLevel = a->startUpLevel;
        nv.ep[i].colorMode    = a->colorMode;
        nv.ep[i].sat          = a->sat;
        nv.ep[i].enhHue       = a->loopActive ? a->loopStoredHue : a->enhHue;
        nv.ep[i].x            = a->x;
        nv.ep[i].y            = a->y;
        nv.ep[i].ct           = a->ct;
        nv.ep[i].startUpCt    = a->startUpCt;
    }
    light_nv_t old;
    if (nv_flashReadNew(1, NV_MODULE_ZCL, NV_ITEM_ZCL_COLOR_CTRL, sizeof(old), (u8 *)&old) == NV_SUCC &&
        !memcmp(&old, &nv, sizeof(nv))) {
        return;
    }
    nv_flashWriteNew(1, NV_MODULE_ZCL, NV_ITEM_ZCL_COLOR_CTRL, sizeof(nv), (u8 *)&nv);
#endif
}

static void ep_attrsRestore(void)
{
#if NV_ENABLE
    light_nv_t nv;
    if (nv_flashReadNew(1, NV_MODULE_ZCL, NV_ITEM_ZCL_COLOR_CTRL, sizeof(nv), (u8 *)&nv) != NV_SUCC) {
        return;
    }
    for (u8 i = 0; i < g_numEps; i++) {
        ep_attrs_t *a = &g_eps[i].a;
        a->onOff        = nv.ep[i].onOff ? ZCL_ONOFF_STATUS_ON : ZCL_ONOFF_STATUS_OFF;
        a->startUpOnOff = nv.ep[i].startUpOnOff;
        a->curLevel     = nv.ep[i].level ? nv.ep[i].level : ZCL_LEVEL_ATTR_MAX_LEVEL;
        a->startUpLevel = nv.ep[i].startUpLevel;
        a->sat          = nv.ep[i].sat;
        a->enhHue       = nv.ep[i].enhHue;
        a->hue          = (a->enhHue >> 8) > ZCL_COLOR_ATTR_HUE_MAX ? ZCL_COLOR_ATTR_HUE_MAX : (a->enhHue >> 8);
        a->x            = nv.ep[i].x;
        a->y            = nv.ep[i].y;
        a->ct           = nv.ep[i].ct;
        a->startUpCt    = nv.ep[i].startUpCt;
        if (nv.mode == g_cfg.mode) {
            /* keep the colour mode only if this device mode supports it */
            u8 cm = nv.ep[i].colorMode;
            if ((cm == ZCL_COLOR_MODE_COLOR_TEMPERATURE_MIREDS && (a->colorCaps & ZCL_COLOR_CAPABILITIES_BIT_COLOR_TEMPERATURE)) ||
                (cm != ZCL_COLOR_MODE_COLOR_TEMPERATURE_MIREDS && (a->colorCaps & ZCL_COLOR_CAPABILITIES_BIT_X_Y_ATTRIBUTES))) {
                a->colorMode = cm;
                a->enhColorMode = cm;
            }
        }
        if (a->ct < a->ctMin) a->ct = a->ctMin;
        if (a->ct > a->ctMax) a->ct = a->ctMax;
    }
#endif
}

/* ------------------------------------------------------------------------------------------------
 * Device settings in their own flash sector (append-only log of 8-byte records).
 */
#define CFG_FLASH_ADDR      0x75000     /* free on this board: OTA area ends at 0x74000, MAC at 0x76000 */
#define CFG_REC_SIZE        8
#define CFG_SECTOR_SIZE     0x1000
#define CFG_MAGIC           0xA5
#define BOARD_MAGIC         0xB7        /* board record: { 0xB7, ledMap, ~ledMap, 0xFF.. }, older builds skip it */

static u16 g_cfgOffset = 0;

static void cfg_default(void)
{
    g_cfg.mode = MODE_RGBCCT;
    g_cfg.freqIdx = PWM_FREQ_DEFAULT_IDX;
    g_cfg.gamma10 = GAMMA10_DEFAULT;
    g_cfg.transition[0] = 0;
    g_cfg.transition[1] = 0;
}

static bool ledMap_valid(u8 m)
{
    u8 a = m & 3, b = (m >> 2) & 3, c = (m >> 4) & 3;
    return (m >> 6) == 0 && a < 3 && b < 3 && c < 3 && a != b && a != c && b != c;
}

static void board_save(void)
{
    u8 rec[CFG_REC_SIZE] = { BOARD_MAGIC, g_cfg.ledMap, (u8)~g_cfg.ledMap, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };

    if (g_cfgOffset + CFG_REC_SIZE > CFG_SECTOR_SIZE) {
        return;                     /* cfg_save() rewrites it after the next erase */
    }
    flash_write(CFG_FLASH_ADDR + g_cfgOffset, CFG_REC_SIZE, rec);
    g_cfgOffset += CFG_REC_SIZE;
}

void cfg_load(void)
{
    u8 rec[CFG_REC_SIZE];

    cfg_default();
    g_cfg.ledMap = LED_MAP_DEFAULT;     /* board wiring: not a setting, survives factory reset */
    for (g_cfgOffset = 0; g_cfgOffset < CFG_SECTOR_SIZE; g_cfgOffset += CFG_REC_SIZE) {
        flash_read(CFG_FLASH_ADDR + g_cfgOffset, CFG_REC_SIZE, rec);
        if (rec[0] == 0xFF) {
            break;
        }
        if (rec[0] == BOARD_MAGIC && rec[2] == (u8)~rec[1] && ledMap_valid(rec[1])) {
            g_cfg.ledMap = rec[1];
        }
        if (rec[0] == CFG_MAGIC && rec[3] == (u8)(rec[1] ^ rec[2] ^ 0x5A) &&
            rec[1] < MODE_NUM && rec[2] < PWM_FREQ_NUM) {
            g_cfg.mode = rec[1];
            g_cfg.freqIdx = rec[2];
            /* bytes 4..7 (added in v5): gamma, transitions, check; erased (0xFF) in older records */
            if (rec[7] == (u8)(rec[4] ^ rec[5] ^ rec[6] ^ 0xC3) && rec[4] >= GAMMA10_MIN && rec[4] <= GAMMA10_MAX) {
                g_cfg.gamma10 = rec[4];
                g_cfg.transition[0] = rec[5];
                g_cfg.transition[1] = rec[6];
            }
        }
    }
    if (g_detectedLedMap != LED_MAP_NONE && ledMap_valid(g_detectedLedMap) && g_detectedLedMap != g_cfg.ledMap) {
        g_cfg.ledMap = g_detectedLedMap;
        board_save();
    }
}

void cfg_save(void)
{
    u8 rec[CFG_REC_SIZE] = { CFG_MAGIC, g_cfg.mode, g_cfg.freqIdx, (u8)(g_cfg.mode ^ g_cfg.freqIdx ^ 0x5A),
                             g_cfg.gamma10, g_cfg.transition[0], g_cfg.transition[1],
                             (u8)(g_cfg.gamma10 ^ g_cfg.transition[0] ^ g_cfg.transition[1] ^ 0xC3) };

    if (g_cfgOffset + CFG_REC_SIZE > CFG_SECTOR_SIZE) {
        flash_erase(CFG_FLASH_ADDR);
        g_cfgOffset = 0;
        if (g_cfg.ledMap != LED_MAP_DEFAULT) {
            board_save();
        }
    }
    flash_write(CFG_FLASH_ADDR + g_cfgOffset, CFG_REC_SIZE, rec);
    g_cfgOffset += CFG_REC_SIZE;
}

/* ------------------------------------------------------------------------------------------------
 * Endpoint set-up
 */
void ep_cfgInit(void)
{
    const char *model = g_modeModelId[g_cfg.mode];
    u8 len = strlen(model);

    g_basic.modelId[0] = len;
    memcpy(&g_basic.modelId[1], model, len);

    g_numEps = (g_cfg.mode == MODE_2CCT) ? 2 : 1;

    for (u8 i = 0; i < MAX_EPS; i++) {
        light_ep_t *L = &g_eps[i];
        memset(L, 0, sizeof(*L));
        L->ep = EP_FIRST + i;
        ep_attrsDefault(L);
    }
    ep_attrsRestore();
    for (u8 i = 0; i < MAX_EPS; i++) {
        g_eps[i].a.onOffTransition = g_cfg.transition[i];
    }
    light_gammaUpdate();

    for (u8 i = 0; i < g_numEps; i++) {
        u8 n = 0;
        u16 *in = g_inClusters[i];
        if (i == 0) {
            in[n++] = ZCL_CLUSTER_GEN_BASIC;
        }
        in[n++] = ZCL_CLUSTER_GEN_IDENTIFY;
        in[n++] = ZCL_CLUSTER_GEN_GROUPS;
        in[n++] = ZCL_CLUSTER_GEN_SCENES;
        in[n++] = ZCL_CLUSTER_GEN_ON_OFF;
        in[n++] = ZCL_CLUSTER_GEN_LEVEL_CONTROL;
        if (mode_hasColor()) {
            in[n++] = ZCL_CLUSTER_LIGHTING_COLOR_CONTROL;
        }
#ifdef ZCL_ZLL_COMMISSIONING
        if (i == 0) {
            in[n++] = ZCL_CLUSTER_TOUCHLINK_COMMISSIONING;
        }
#endif
        af_simple_descriptor_t *d = &g_epDesc[i];
        d->app_profile_id = HA_PROFILE_ID;
        d->app_dev_id = mode_deviceId();
        d->endpoint = EP_FIRST + i;
        d->app_dev_ver = 1;
        d->reserved = 0;
        d->app_in_cluster_count = n;
        d->app_out_cluster_count = (i == 0) ? ARRAY_SIZE(g_outClusters) : 0;
        d->app_in_cluster_lst = in;
        d->app_out_cluster_lst = (u16 *)g_outClusters;
    }
}

void ep_registerAll(void)
{
    for (u8 i = 0; i < g_numEps; i++) {
        const zcl_specClusterInfo_t *list = g_epClusters[i];
        u8 num = CLUSTERS_PER_EP;
        if (i != 0) {           /* basic cluster only on the first endpoint */
            list++;
            num--;
        }
        if (!mode_hasColor()) {  /* colour cluster is the last one */
            num--;
        }
        zcl_register(EP_FIRST + i, num, (zcl_specClusterInfo_t *)list);
    }
}
