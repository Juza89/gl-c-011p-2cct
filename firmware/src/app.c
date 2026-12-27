/********************************************************************************************************
 * @file    app.c
 *
 * @brief   GL-C-011P custom firmware: start-up, Zigbee stack and BDB commissioning callbacks.
 *          Based on the Telink Zigbee SDK sampleLight example.
 *******************************************************************************************************/
#include "app.h"

/* ------------------------------------------------------------------------------------------------
 * OTA
 */
static void app_otaProcessMsgHandler(u8 evt, u8 status);

static ota_callBack_t g_otaCb = {
    app_otaProcessMsgHandler,
};

static ota_preamble_t g_otaInfo = {
    .fileVer          = FILE_VERSION,
    .imageType        = IMAGE_TYPE,
    .manufacturerCode = MANUFACTURER_CODE_TELINK,
};

/* ------------------------------------------------------------------------------------------------
 * Stack callbacks
 */
static const zdo_appIndCb_t g_appCbLst = {
    bdb_zdoStartDevCnf,             /* start device confirm */
    NULL,                           /* reset confirm */
    NULL,                           /* device announce indication */
    app_leaveIndHandler,            /* leave indication */
    app_leaveCnfHandler,            /* leave confirm */
    app_nwkUpdateIndicateHandler,   /* nwk update indication */
    NULL,                           /* permit join indication */
    NULL,                           /* nlme sync confirm */
    NULL,                           /* TC join indication */
    NULL,                           /* TC frame counter indication */
    app_nwkStatusIndHandler,        /* nwk status indication */
};

static void app_bdbInitCb(u8 status, u8 joinedNetwork);
static void app_bdbCommissioningCb(u8 status, void *arg);
static void app_bdbIdentifyCb(u8 endpoint, u16 srcAddr, u16 identifyTime);

bdb_appCb_t g_appBdbCb = {
    app_bdbInitCb,
    app_bdbCommissioningCb,
    app_bdbIdentifyCb,
    NULL
};

bdb_commissionSetting_t g_bdbCommissionSetting = {
    .linkKey.tcLinkKey.keyType = SS_GLOBAL_LINK_KEY,
    .linkKey.tcLinkKey.key = (u8 *)tcLinkKeyCentralDefault,
    .linkKey.distributeLinkKey.keyType = MASTER_KEY,
    .linkKey.distributeLinkKey.key = (u8 *)linkKeyDistributedMaster,
    .linkKey.touchLinkKey.keyType = MASTER_KEY,
    .linkKey.touchLinkKey.key = (u8 *)touchLinkKeyMaster,
#if TOUCHLINK_SUPPORT
    .touchlinkEnable = 1,
#else
    .touchlinkEnable = 0,
#endif
    .touchlinkChannel = DEFAULT_CHANNEL,
    .touchlinkLqiThreshold = 0xA0,
};

static struct {
    u8 keyType;
    u8 key[16];
} g_tcLinkKey;

static ev_timer_event_t *g_steerTimerEvt = NULL;
static ev_timer_event_t *g_rejoinBackoffTimerEvt = NULL;
static ev_timer_event_t *g_attrsStoreTimerEvt = NULL;
static ev_timer_event_t *g_announceTimerEvt = NULL;
static u8 g_announceLeft;

/* Send the model ID report a few times after joining: the first one usually lands while
 * Zigbee2MQTT is still interviewing, the later ones cover a lost frame. */
static s32 app_announceCb(void *arg)
{
    basic_announce();
    if (--g_announceLeft == 0) {
        g_announceTimerEvt = NULL;
        return -1;
    }
    return (g_announceLeft == 1) ? 20 * 1000 : 4 * 1000;
}

static void app_announceStart(void)
{
    if (g_announceTimerEvt) {
        TL_ZB_TIMER_CANCEL(&g_announceTimerEvt);
    }
    g_announceLeft = 3;
    g_announceTimerEvt = TL_ZB_TIMER_SCHEDULE(app_announceCb, NULL, 300);
}

/* ------------------------------------------------------------------------------------------------
 * Commissioning
 */
static s32 app_bdbNetworkSteerStart(void *arg)
{
    bdb_networkSteerStart();
    g_steerTimerEvt = NULL;
    return -1;
}

static void app_steerLater(u16 minMs, u16 maxMs)
{
    u16 jitter;
    do {
        jitter = zb_random() % maxMs;
    } while (jitter < minMs);
    if (g_steerTimerEvt) {
        TL_ZB_TIMER_CANCEL(&g_steerTimerEvt);
    }
    g_steerTimerEvt = TL_ZB_TIMER_SCHEDULE(app_bdbNetworkSteerStart, NULL, jitter);
}

static s32 app_rejoinBackoff(void *arg)
{
    static bool rejoinMode = REJOIN_SECURITY;

    if (zb_isDeviceFactoryNew()) {
        g_rejoinBackoffTimerEvt = NULL;
        return -1;
    }
    zb_rejoinSecModeSet(rejoinMode);
    zb_rejoinReq(zb_apsChannelMaskGet(), g_bdbAttrs.scanDuration);
    rejoinMode = !rejoinMode;
    return 0;
}

static void app_bdbInitCb(u8 status, u8 joinedNetwork)
{
    if (status != BDB_INIT_STATUS_SUCCESS) {
        return;
    }
    if (joinedNetwork) {
        ota_queryStart(OTA_PERIODIC_QUERY_INTERVAL);
        app_announceStart();
    } else {
        app_steerLater(1, 0x0fff);
    }
}

static void app_bdbCommissioningCb(u8 status, void *arg)
{
    switch (status) {
    case BDB_COMMISSION_STA_SUCCESS:
        /* joined: blink the light twice */
        for (u8 i = 0; i < g_numEps; i++) {
            light_blink(&g_eps[i], 2, 300, 300);
        }
        if (g_steerTimerEvt) {
            TL_ZB_TIMER_CANCEL(&g_steerTimerEvt);
        }
        if (g_rejoinBackoffTimerEvt) {
            TL_ZB_TIMER_CANCEL(&g_rejoinBackoffTimerEvt);
        }
        ota_queryStart(OTA_PERIODIC_QUERY_INTERVAL);
        app_announceStart();
        break;
    case BDB_COMMISSION_STA_NO_NETWORK:
    case BDB_COMMISSION_STA_TCLK_EX_FAILURE:
    case BDB_COMMISSION_STA_TARGET_FAILURE:
        app_steerLater(5000, 10000);
        break;
    case BDB_COMMISSION_STA_REJOIN_FAILURE:
        if (!g_rejoinBackoffTimerEvt) {
            g_rejoinBackoffTimerEvt = TL_ZB_TIMER_SCHEDULE(app_rejoinBackoff, NULL, 60 * 1000);
        }
        break;
    case BDB_COMMISSION_STA_FORMATION_DONE:
        tl_zbMacChannelSet(DEFAULT_CHANNEL);
        break;
    default:
        break;
    }
}

static void app_bdbIdentifyCb(u8 endpoint, u16 srcAddr, u16 identifyTime)
{
    app_identifyStart(endpoint, identifyTime);
}

static void app_otaProcessMsgHandler(u8 evt, u8 status)
{
    if (evt == OTA_EVT_COMPLETE) {
        if (status == ZCL_STA_SUCCESS) {
            extern void ota_guard_arm(void);
            extern void ota_guard_disarm(void);
            ota_guard_arm();            /* rollback record; see ota_guard.c */
            ota_mcuReboot();
            ota_guard_disarm();         /* only reached if the new image was rejected */
            ota_queryStart(OTA_PERIODIC_QUERY_INTERVAL);
        } else {
            ota_queryStart(OTA_PERIODIC_QUERY_INTERVAL);
        }
    }
}

s32 app_softResetCb(void *arg)
{
    SYSTEM_RESET();
    return -1;
}

void app_leaveCnfHandler(nlme_leave_cnf_t *pLeaveCnf)
{
    if (pLeaveCnf->status == SUCCESS) {
        TL_ZB_TIMER_SCHEDULE(app_softResetCb, NULL, 2 * 1000);
    }
}

void app_leaveIndHandler(nlme_leave_ind_t *pLeaveInd)
{
}

bool app_nwkUpdateIndicateHandler(nwkCmd_nwkUpdate_t *pNwkUpdate)
{
    return FALSE;
}

void app_nwkStatusIndHandler(zdo_nwk_status_ind_t *pNwkStatusInd)
{
    if (pNwkStatusInd->status == NWK_COMMAND_STATUS_BAD_FRAME_COUNTER) {
        tl_zb_normal_neighbor_entry_t *nbe = nwk_neTblGetByShortAddr(pNwkStatusInd->shortAddr);
        if (nbe && (nbe->frameCounterFailCnt >= 10) && (nbe->receivedFrameCnt < nbe->incomingFrameCnt)) {
            nbe->incomingFrameCnt = 0;
        }
    } else if (pNwkStatusInd->status == NWK_COMMAND_STATUS_BAD_KEY_SEQUENCE_NUMBER) {
        zb_rejoinSecModeSet(REJOIN_INSECURITY);
        zb_rejoinReq(zb_apsChannelMaskGet(), g_bdbAttrs.scanDuration);
    }
}

/* ------------------------------------------------------------------------------------------------
 * Main task
 */
static s32 app_attrsStoreTimerCb(void *arg)
{
    ep_attrsSave();
    g_attrsStoreTimerEvt = NULL;
    return -1;
}

/* ------------------------------------------------------------------------------------------------
 * Stack use: the free RAM between the variables and the stack is filled with a pattern at boot;
 * the part never overwritten since then is readable as Basic attribute 0xF002.
 */
#define STACK_PATTERN       0x5AA5C33Cu
#define STACK_SKIP          0x100       /* past .sdk_version, which follows the variables */

extern u8 _end_custom_bss_[];
u16 g_stackFree = 0;

static u32 stack_bottom(void)
{
    return (((u32)_end_custom_bss_) + STACK_SKIP + 3) & ~3u;
}

/* Called first thing in main(): paints below its own frame only. */
void stack_paint(void)
{
    volatile u32 mark = 0;
    u32 top = ((u32)&mark - 64) & ~3u;
    for (u32 p = stack_bottom(); p < top; p += 4) {
        *(volatile u32 *)p = STACK_PATTERN;
    }
}

void stack_measure(void)
{
    u32 p = stack_bottom();
    u32 end = 0x848000;
    while (p < end && *(volatile u32 *)p == STACK_PATTERN) {
        p += 4;
    }
    g_stackFree = (u16)(p - stack_bottom());
}

static void app_task(void)
{
    static u32 measureTick = 0;
    if (clock_time_exceed(measureTick, 1000 * 1000)) {
        measureTick = clock_time();
        stack_measure();
    }
    ui_task();
    if (BDB_STATE_GET() == BDB_STATE_IDLE) {
        report_handler();
    }
    if (g_attrsDirty) {
        g_attrsDirty = FALSE;
        if (g_attrsStoreTimerEvt) {
            TL_ZB_TIMER_CANCEL(&g_attrsStoreTimerEvt);
        }
        g_attrsStoreTimerEvt = TL_ZB_TIMER_SCHEDULE(app_attrsStoreTimerCb, NULL, 1000);
    }
}

static void app_sysException(void)
{
    SYSTEM_RESET();
}

void user_init(bool isRetention)
{
    (void)isRetention;

    sys_exceptHandlerRegister(app_sysException);

    /* settings first: they decide the PWM frequency and the endpoints */
    cfg_load();
    hw_pwmInit();
    ep_cfgInit();
    ui_init();

    /* stack */
    zb_init();
    zb_zdoCbRegister((zdo_appIndCb_t *)&g_appCbLst);

    af_nodeDescManuCodeUpdate(MANUFACTURER_CODE_TELINK);
    zcl_init(app_zclProcessIncomingMsg);
    for (u8 i = 0; i < g_numEps; i++) {
        af_endpointRegister(EP_FIRST + i, &g_epDesc[i], zcl_rx_handler, NULL);
    }
    zcl_reportingTabInit();
    ep_registerAll();       /* applies start-up on/off, level, colour temperature */
    ota_init(OTA_TYPE_CLIENT, &g_epDesc[0], &g_otaInfo, &g_otaCb);

    light_renderAll();

    ev_on_poll(EV_POLL_IDLE, app_task);

    if (bdb_preInstallCodeLoad(&g_tcLinkKey.keyType, g_tcLinkKey.key) == RET_OK) {
        g_bdbCommissionSetting.linkKey.tcLinkKey.keyType = g_tcLinkKey.keyType;
        g_bdbCommissionSetting.linkKey.tcLinkKey.key = g_tcLinkKey.key;
    }

    /* default reporting (Zigbee2MQTT configures its own on interview) */
    u8 reportableChange[2] = { 0, 0 };
    for (u8 i = 0; i < g_numEps; i++) {
        u8 ep = EP_FIRST + i;
        bdb_defaultReportingCfg(ep, HA_PROFILE_ID, ZCL_CLUSTER_GEN_ON_OFF, ZCL_ATTRID_ONOFF,
                                1, 120, reportableChange);
        bdb_defaultReportingCfg(ep, HA_PROFILE_ID, ZCL_CLUSTER_GEN_LEVEL_CONTROL, ZCL_ATTRID_LEVEL_CURRENT_LEVEL,
                                1, 120, reportableChange);
        if (g_eps[i].a.colorCaps & ZCL_COLOR_CAPABILITIES_BIT_COLOR_TEMPERATURE) {
            bdb_defaultReportingCfg(ep, HA_PROFILE_ID, ZCL_CLUSTER_LIGHTING_COLOR_CONTROL,
                                    ZCL_ATTRID_COLOR_TEMPERATURE_MIREDS, 1, 120, reportableChange);
        }
        if (g_eps[i].a.colorCaps & ZCL_COLOR_CAPABILITIES_BIT_X_Y_ATTRIBUTES) {
            bdb_defaultReportingCfg(ep, HA_PROFILE_ID, ZCL_CLUSTER_LIGHTING_COLOR_CONTROL,
                                    ZCL_ATTRID_CURRENT_X, 1, 120, reportableChange);
            bdb_defaultReportingCfg(ep, HA_PROFILE_ID, ZCL_CLUSTER_LIGHTING_COLOR_CONTROL,
                                    ZCL_ATTRID_CURRENT_Y, 1, 120, reportableChange);
        }
    }

    bdb_init(&g_epDesc[0], &g_bdbCommissionSetting, &g_appBdbCb, 1);

    ui_powerCycleInit();
    cfg_modeTrialArm();
}
