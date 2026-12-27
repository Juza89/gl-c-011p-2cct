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
static anim_t g_anPool[ANIM_POOL_NUM];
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

/* The stock model IDs are kept for the stock single-light modes, so Zigbee2MQTT's built-in Gledopto
 * support keeps working there. The multi-light modes get their own model IDs (external converter). */
const char *g_modeModelId[MODE_NUM] = {
    "GL-C-011P-RGB+CCT",/* RGB+CCT: two lights */
    "GL-C-007P",        /* RGBW */
    "GL-C-003P",        /* RGB */
    "GL-C-006P",        /* CCT */
    "GL-C-011P-5DIM",   /* Dimmer: five lights */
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
    { ATTRID_GL_STACK_FREE,               ZCL_DATA_TYPE_UINT16,   R__, (u8 *)&g_stackFree },
    { ZCL_ATTRID_GLOBAL_CLUSTER_REVISION, ZCL_DATA_TYPE_UINT16,   R__, (u8 *)&zcl_attr_global_clusterRevision },
};

/* Unsolicited Basic report of the model ID (and manufacturer) to the coordinator.
 * Zigbee2MQTT keeps a device's cached model ID across a leave + rejoin, so after a mode change it
 * would keep using the previous mode's definition. zigbee-herdsman updates its cached Basic
 * attributes from any genBasic attributeReport, and Zigbee2MQTT then re-resolves the definition. */
void basic_announce(void)
{
    static struct {
        u8 numAttr;
        zclReport_t attr[2];
    } rpt;
    epInfo_t dst;

    memset(&dst, 0, sizeof(dst));
    dst.dstAddrMode = APS_SHORT_DSTADDR_WITHEP;
    dst.dstAddr.shortAddr = 0x0000;
    dst.dstEp = 1;
    dst.profileId = HA_PROFILE_ID;

    rpt.numAttr = 2;
    rpt.attr[0].attrID = ZCL_ATTRID_BASIC_MODEL_ID;
    rpt.attr[0].dataType = ZCL_DATA_TYPE_CHAR_STR;
    rpt.attr[0].attrData = g_basic.modelId;
    rpt.attr[1].attrID = ZCL_ATTRID_BASIC_MFR_NAME;
    rpt.attr[1].dataType = ZCL_DATA_TYPE_CHAR_STR;
    rpt.attr[1].attrData = g_basic.manuName;
    zcl_sendReportAttrsCmd(EP_FIRST, &dst, TRUE, ZCL_FRAME_SERVER_CLIENT_DIR,
                           ZCL_CLUSTER_GEN_BASIC, (zclReportCmd_t *)&rpt);
}

#define EPN 0
#include "ep_tables.inc"
#undef EPN
#define EPN 1
#include "ep_tables.inc"
#undef EPN
#define EPN 2
#include "ep_tables.inc"
#undef EPN
#define EPN 3
#include "ep_tables.inc"
#undef EPN
#define EPN 4
#include "ep_tables.inc"
#undef EPN

static const zcl_specClusterInfo_t *const g_epClusters[MAX_EPS] = { clusters0, clusters1, clusters2, clusters3, clusters4 };
#define CLUSTERS_PER_EP     ARRAY_SIZE(clusters0)

/* ------------------------------------------------------------------------------------------------
 * Simple descriptors (built at start-up for the stored mode)
 */
static u16 g_inClusters[MAX_EPS][8];
static const u16 g_outClusters[] = { ZCL_CLUSTER_OTA };
af_simple_descriptor_t g_epDesc[MAX_EPS];

static u8 mode_numEps(void)
{
    switch (g_cfg.mode) {
    case MODE_RGBCCT:   return 2;
    case MODE_2CCT:     return 2;
    case MODE_DIMMER:   return 5;
    default:            return 1;
    }
}

static bool mode_hasColor(void)
{
    return g_cfg.mode != MODE_DIMMER;
}

#define CAPS_RGB    (ZCL_COLOR_CAPABILITIES_BIT_HUE_SATURATION | ZCL_COLOR_CAPABILITIES_BIT_ENHANCED_HUE | \
                     ZCL_COLOR_CAPABILITIES_BIT_COLOR_LOOP | ZCL_COLOR_CAPABILITIES_BIT_X_Y_ATTRIBUTES)

/* Colour capabilities of endpoint index i in the stored mode. */
static u16 mode_colorCaps(u8 i)
{
    switch (g_cfg.mode) {
    case MODE_RGBCCT:   /* ep 11 colour, ep 12 tunable white */
        return (i == 0) ? CAPS_RGB : ZCL_COLOR_CAPABILITIES_BIT_COLOR_TEMPERATURE;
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

static u16 mode_deviceId(u8 i)
{
    switch (g_cfg.mode) {
    case MODE_RGBCCT:   return (i == 0) ? HA_DEV_COLOR_DIMMABLE_LIGHT : HA_DEV_COLOR_TEMPERATURE_LIGHT;
    case MODE_RGBW:     return HA_DEV_EXTENDED_COLOR_LIGHT;
    case MODE_RGB:      return HA_DEV_COLOR_DIMMABLE_LIGHT;
    case MODE_CCT:
    case MODE_2CCT:     return HA_DEV_COLOR_TEMPERATURE_LIGHT;
    default:            return HA_DEV_DIMMABLE_LIGHT;
    }
}

static void ep_attrsDefault(light_ep_t *L, u8 i)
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
    a->colorCaps    = mode_colorCaps(i);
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

/* v11 and older stored two endpoints. The NV driver only finds an item if the stored length is a
 * multiple of the length asked for, so the old 33-byte item is read with its own length. */
#define LIGHT_NV_V11_LEN    (1 + 2 * sizeof(ep_nv_t))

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
    u8 numSaved = MAX_EPS;
    memset(&nv, 0, sizeof(nv));
    if (nv_flashReadNew(1, NV_MODULE_ZCL, NV_ITEM_ZCL_COLOR_CTRL, sizeof(nv), (u8 *)&nv) != NV_SUCC) {
        memset(&nv, 0, sizeof(nv));
        if (nv_flashReadNew(1, NV_MODULE_ZCL, NV_ITEM_ZCL_COLOR_CTRL, LIGHT_NV_V11_LEN, (u8 *)&nv) != NV_SUCC) {
            return;
        }
        numSaved = 2;
    }
    for (u8 i = 0; i < g_numEps && i < numSaved; i++) {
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
#define EXTRA_MAGIC         0xA6        /* v12: { 0xA6, transition 3..5, check, 0xFF.. }, older builds skip it */
#define TRIAL_START_MAGIC   0xD1        /* v12 mode trial: { 0xD1, previous mode, ~previous mode, 0xFF.. } */
#define TRIAL_BOOT_MAGIC    0xD2        /* one boot during the trial */
#define TRIAL_END_MAGIC     0xD3        /* trial over: the new mode ran long enough */
#define TRIAL_MAX_BOOTS     3           /* boots that may fail before the previous mode comes back */
#define TRIAL_CONFIRM_MS    (60 * 1000)

static u16 g_cfgOffset = 0;
static bool g_extraOnFlash = FALSE;
static u8 g_trialPrev = 0xFF;           /* previous mode while a mode trial runs, 0xFF = no trial */

static void cfg_default(void)
{
    g_cfg.mode = MODE_RGBCCT;
    g_cfg.freqIdx = PWM_FREQ_DEFAULT_IDX;
    g_cfg.gamma10 = GAMMA10_DEFAULT;
    for (u8 i = 0; i < MAX_EPS; i++) {
        g_cfg.transition[i] = 0;
    }
}

static bool ledMap_valid(u8 m)
{
    u8 a = m & 3, b = (m >> 2) & 3, c = (m >> 4) & 3;
    return (m >> 6) == 0 && a < 3 && b < 3 && c < 3 && a != b && a != c && b != c;
}

static void rec_write(const u8 *rec)
{
    flash_write(CFG_FLASH_ADDR + g_cfgOffset, CFG_REC_SIZE, (u8 *)rec);
    g_cfgOffset += CFG_REC_SIZE;
}

static void board_write(void)
{
    u8 rec[CFG_REC_SIZE] = { BOARD_MAGIC, g_cfg.ledMap, (u8)~g_cfg.ledMap, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
    rec_write(rec);
}

static void settings_write(void)
{
    u8 rec[CFG_REC_SIZE] = { CFG_MAGIC, g_cfg.mode, g_cfg.freqIdx, (u8)(g_cfg.mode ^ g_cfg.freqIdx ^ 0x5A),
                             g_cfg.gamma10, g_cfg.transition[0], g_cfg.transition[1],
                             (u8)(g_cfg.gamma10 ^ g_cfg.transition[0] ^ g_cfg.transition[1] ^ 0xC3) };
    rec_write(rec);

    u8 t2 = g_cfg.transition[2], t3 = g_cfg.transition[3], t4 = g_cfg.transition[4];
    if (t2 | t3 | t4 | g_extraOnFlash) {
        u8 ex[CFG_REC_SIZE] = { EXTRA_MAGIC, t2, t3, t4, (u8)(t2 ^ t3 ^ t4 ^ 0x96), 0xFF, 0xFF, 0xFF };
        rec_write(ex);
        g_extraOnFlash = TRUE;
    }
}

static void trial_write(u8 magic, u8 prev)
{
    u8 rec[CFG_REC_SIZE] = { magic, prev, (u8)~prev, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
    rec_write(rec);
}

/* Room for 'n' more records; when the sector is full, start it again with the current state. */
static void cfg_room(u8 n)
{
    if (g_cfgOffset + n * CFG_REC_SIZE <= CFG_SECTOR_SIZE) {
        return;
    }
    flash_erase(CFG_FLASH_ADDR);
    g_cfgOffset = 0;
    g_extraOnFlash = FALSE;
    if (g_cfg.ledMap != LED_MAP_DEFAULT) {
        board_write();
    }
    settings_write();
    if (g_trialPrev != 0xFF) {
        trial_write(TRIAL_START_MAGIC, g_trialPrev);    /* boot count restarts: errs towards keeping the mode */
    }
}

static void board_save(void)
{
    cfg_room(4);
    board_write();
}

static s32 trial_confirmCb(void *arg)
{
    cfg_modeTrialEnd();
    return -1;
}

void cfg_load(void)
{
    u8 rec[CFG_REC_SIZE];
    u8 trialBoots = 0;

    cfg_default();
    g_cfg.ledMap = LED_MAP_DEFAULT;     /* board wiring: not a setting, survives factory reset */
    g_extraOnFlash = FALSE;
    g_trialPrev = 0xFF;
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
        if (rec[0] == EXTRA_MAGIC && rec[4] == (u8)(rec[1] ^ rec[2] ^ rec[3] ^ 0x96)) {
            g_cfg.transition[2] = rec[1];
            g_cfg.transition[3] = rec[2];
            g_cfg.transition[4] = rec[3];
            g_extraOnFlash = TRUE;
        }
        if (rec[0] == TRIAL_START_MAGIC && rec[2] == (u8)~rec[1] && rec[1] < MODE_NUM) {
            g_trialPrev = rec[1];
            trialBoots = 0;
        }
        if (rec[0] == TRIAL_BOOT_MAGIC) {
            trialBoots++;
        }
        if (rec[0] == TRIAL_END_MAGIC) {
            g_trialPrev = 0xFF;
        }
    }
    if (g_detectedLedMap != LED_MAP_NONE && ledMap_valid(g_detectedLedMap) && g_detectedLedMap != g_cfg.ledMap) {
        g_cfg.ledMap = g_detectedLedMap;
        board_save();
    }

    /* Mode trial: a new mode that keeps resetting the chip (crash, watchdog) before it has run for
     * TRIAL_CONFIRM_MS falls back to the mode it came from, so the controller stays reachable. */
    if (g_trialPrev != 0xFF) {
        if (trialBoots >= TRIAL_MAX_BOOTS) {
            g_cfg.mode = g_trialPrev;
            cfg_room(3);
            settings_write();
            g_trialPrev = 0xFF;
            trial_write(TRIAL_END_MAGIC, 0xFF);
        } else {
            cfg_room(2);
            trial_write(TRIAL_BOOT_MAGIC, 0xFF);
        }
    }
}

/* Call once the timers run (user_init): ends a mode trial after TRIAL_CONFIRM_MS. */
void cfg_modeTrialArm(void)
{
    if (g_trialPrev != 0xFF) {
        TL_ZB_TIMER_SCHEDULE(trial_confirmCb, NULL, TRIAL_CONFIRM_MS);
    }
}

/* The OPT button changed the mode (already saved): watch the next boots. */
void cfg_modeTrialStart(u8 prevMode)
{
    if (prevMode >= MODE_NUM || prevMode == g_cfg.mode) {
        return;
    }
    g_trialPrev = prevMode;
    cfg_room(2);
    trial_write(TRIAL_START_MAGIC, prevMode);
}

void cfg_modeTrialEnd(void)
{
    if (g_trialPrev == 0xFF) {
        return;
    }
    g_trialPrev = 0xFF;
    cfg_room(2);
    trial_write(TRIAL_END_MAGIC, 0xFF);
}

void cfg_save(void)
{
    cfg_room(4);
    settings_write();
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

    g_numEps = mode_numEps();

    u8 pool = 0;
    for (u8 i = 0; i < MAX_EPS; i++) {
        light_ep_t *L = &g_eps[i];
        memset(L, 0, sizeof(*L));
        L->ep = EP_FIRST + i;
        ep_attrsDefault(L, i);
        if (i < g_numEps) {
            /* transition slots: level only, + colour temperature, or all six */
            u16 caps = L->a.colorCaps;
            u8 n = (caps & (ZCL_COLOR_CAPABILITIES_BIT_HUE_SATURATION | ZCL_COLOR_CAPABILITIES_BIT_X_Y_ATTRIBUTES)) ? AN_NUM :
                   (caps & ZCL_COLOR_CAPABILITIES_BIT_COLOR_TEMPERATURE) ? 2 : 1;
            if (pool + n > ANIM_POOL_NUM) {     /* cannot happen with the modes above; stay safe */
                n = (pool < ANIM_POOL_NUM) ? 1 : 0;
            }
            L->an = &g_anPool[pool];
            L->anNum = n;
            pool += n;
        }
    }
    memset(g_anPool, 0, sizeof(g_anPool));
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
        d->app_dev_id = mode_deviceId(i);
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
