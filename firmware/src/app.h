/********************************************************************************************************
 * @file    app.h
 *
 * @brief   GL-C-011P custom firmware: shared definitions.
 *
 * Device modes (OPT button cycles through them, like the stock firmware, plus 2xCCT):
 *   RGB+CCT - two lights: ep 11 = colour on R,G,B, ep 12 = tunable white on C,W (LED white)
 *   RGBW    - one light (ep 11): colour on R,G,B, white on W                 (LED yellow)
 *   RGB     - one light (ep 11): colour on R,G,B                             (LED blue)
 *   CCT     - one light (ep 11): tunable white on C,W                        (LED green)
 *   DIMMER  - five lights: ep 11..15 = R, G, B, C, W, each dimmed on its own  (LED red)
 *   2xCCT   - two lights: ep 11 = R(warm)+G(cool), ep 12 = C(cool)+W(warm)   (LED pink)
 *******************************************************************************************************/
#pragma once

#include "tl_common.h"
#include "zb_api.h"
#include "zcl_include.h"
#include "bdb.h"
#include "ota.h"

#define EP_FIRST                0x0B    /* stock firmware uses endpoint 11 */
#define MAX_EPS                 5

typedef enum {
    MODE_RGBCCT = 0,
    MODE_RGBW,
    MODE_RGB,
    MODE_CCT,
    MODE_DIMMER,
    MODE_2CCT,
    MODE_NUM
} dev_mode_t;

/* Colour temperature range (mireds) reported to the coordinator: 2000 K .. 6500 K. */
#define CT_MIN_MIREDS           153
#define CT_MAX_MIREDS           500

/* Persistent device settings, kept in a sector of their own so that a network leave or a
 * Zigbee factory reset does not clear them (factory reset restores defaults explicitly). */
typedef struct {
    u8 mode;            /* dev_mode_t */
    u8 freqIdx;         /* index into pwm frequency table (also Basic attribute 0xF000) */
    u8 gamma10;         /* brightness gamma x10, 10 = linear .. 30 (also Basic attribute 0xF001) */
    u8 transition[MAX_EPS]; /* default on/off fade per endpoint, 1/10 s (Level attribute 0x0010) */
    u8 ledMap;          /* indicator LED wiring: 2-bit index into {PB1, PA0, PA1} for R, G, B */
} dev_cfg_t;

#define LED_MAP_DEFAULT         0x24    /* GL-C-011P stock 0x29: R = PB1, G = PA0, B = PA1 */
#define LED_MAP_NONE            0xFF

/* LED wiring read from the stock image on the first boot after a crossgrade (ota_guard.c),
 * LED_MAP_NONE if there was nothing to read. cfg_load() stores it. */
extern u8 g_detectedLedMap;

#define GAMMA10_MIN             10
#define GAMMA10_MAX             30
#define GAMMA10_DEFAULT         10      /* linear, as before */
#define TRANSITION_MAX          255     /* 25.5 s */

/* Manufacturer-specific attributes on the Basic cluster (endpoint 11) */
#define ATTRID_GL_PWM_FREQ      0xF000  /* enum8: 0..5 = 600, 800, 1000, 2000, 4000, 8000 Hz */
#define ATTRID_GL_GAMMA         0xF001  /* uint8: gamma x10 */
#define ATTRID_GL_STACK_FREE    0xF002  /* uint16, read only: stack never used since boot, bytes */

extern u16 g_stackFree;
void stack_paint(void);
void basic_announce(void);
void stack_measure(void);

extern dev_cfg_t g_cfg;
void cfg_load(void);
void cfg_save(void);
void cfg_modeTrialArm(void);
void cfg_modeTrialStart(u8 prevMode);
void cfg_modeTrialEnd(void);

/* ZCL attributes of one light endpoint. */
typedef struct {
    /* identify */
    u16 identifyTime;
    /* groups */
    u8  groupNameSupport;
    /* scenes */
    u8  sceneCount;
    u8  currentScene;
    u8  sceneNameSupport;
    bool sceneValid;
    u16 currentGroup;
    /* on/off */
    bool onOff;
    bool globalSceneControl;
    u16 onTime;
    u16 offWaitTime;
    u8  startUpOnOff;
    /* level */
    u8  curLevel;
    u16 remainingTime;
    u8  minLevel;
    u8  maxLevel;
    u8  levelOptions;
    u8  startUpLevel;
    u16 onOffTransition;    /* 1/10 s, default fade for on/off */
    /* colour */
    u8  colorMode;
    u8  enhColorMode;
    u8  colorOptions;
    u8  numPrimaries;
    u16 colorCaps;
    u8  hue;
    u8  sat;
    u16 enhHue;
    u16 x;
    u16 y;
    u8  loopActive;
    u8  loopDir;
    u16 loopTime;
    u16 loopStartHue;
    u16 loopStoredHue;
    u16 ct;
    u16 ctMin;
    u16 ctMax;
    u16 ctCoupleMin;
    u16 startUpCt;
    u16 colorRemainingTime;
} ep_attrs_t;

/* Transition engine: one value animated in 100 ms ticks, fixed point x256. */
typedef struct {
    s32 cur;            /* x256 */
    s32 step;           /* continuous move: per tick, x256 */
    s32 target;
    s32 start;          /* timed move: start value x256 */
    u16 total;          /* timed move: length in ticks */
    u16 remain;         /* ticks left, 0xFFFF = continuous move until limit */
} anim_t;

#define ANIM_TICK_MS        20      /* 50 updates per second */
#define ANIM_TICKS_PER_DS   (100 / ANIM_TICK_MS)
u32 ease_q12(u32 q);

/* Level first, colour temperature second: a colour-temperature-only endpoint gets 2 slots, a
 * dimmer endpoint 1 (see ep_cfgInit). Slots come from one small pool to save RAM. */
enum { AN_LEVEL, AN_CT, AN_HUE, AN_SAT, AN_X, AN_Y, AN_NUM };
#define ANIM_POOL_NUM       8       /* the most any mode needs: RGB+CCT = 6 + 2 */

typedef struct {
    ep_attrs_t a;
    anim_t *an;         /* anNum slots from the pool: never index at or past anNum */
    u8  anNum;
    ev_timer_event_t *animTimer;
    ev_timer_event_t *timedOffTimer;
    ev_timer_event_t *identifyTimer;
    ev_timer_event_t *blinkTimer;
    u8  ep;
    bool levelWithOnOff;
    bool blinkDark;     /* output forced dark by identify blinking */
    u8  blinkLeft;
    u16 blinkOn;
    u16 blinkOff;
    ev_timer_event_t *breatheTimer;
    u8  breatheLeft;    /* breathe cycles left (identify "breathe" effect) */
    u8  breatheStep;    /* step within the current 1 s cycle, 0..BREATHE_STEPS-1 */
    bool breatheActive;
    bool breatheFinish; /* finish_effect: stop at the end of the current cycle */
    ev_timer_event_t *fadeTimer;
    u32 fade;           /* on/off fade factor as shown, 0 .. FADE_ONE (already eased) */
    u32 fadeFrom;       /* factor when the current fade started */
    u32 fadeTarget;     /* 0 or FADE_ONE */
    u16 fadeTotal;      /* fade length in steps */
    u16 fadeElapsed;
} light_ep_t;

#define FADE_ONE    0x10000

extern light_ep_t g_eps[MAX_EPS];
extern u8 g_numEps;
extern bool g_attrsDirty;

static inline light_ep_t *ep_get(u8 endpoint)
{
    u8 i = endpoint - EP_FIRST;
    return (i < g_numEps) ? &g_eps[i] : NULL;
}

/* ep_cfg.c */
void ep_cfgInit(void);
void ep_registerAll(void);
void ep_attrsSave(void);
extern af_simple_descriptor_t g_epDesc[MAX_EPS];
extern const char *g_modeModelId[MODE_NUM];

/* light.c */
extern const u16 g_pwmFreqTab[];
#define PWM_FREQ_NUM            6
#define PWM_FREQ_DEFAULT_IDX    2       /* 1000 Hz */
void hw_pwmInit(void);
void hw_pwmSetFreq(u8 idx);
void light_render(light_ep_t *L);
void light_gammaUpdate(void);
void light_fadeTo(light_ep_t *L, bool on, u16 time);
void light_breathe(light_ep_t *L, u8 cycles);
void light_breatheFinish(light_ep_t *L);
void light_breatheStop(light_ep_t *L);
void light_renderAll(void);
void light_blink(light_ep_t *L, u8 times, u16 onMs, u16 offMs);
void light_blinkStop(light_ep_t *L);

/* zcl_light.c */
void light_onOffSet(light_ep_t *L, u8 cmd);
void light_animStopAll(light_ep_t *L);
void app_zclProcessIncomingMsg(zclIncoming_t *pInHdlrMsg);
status_t app_basicCb(zclIncomingAddrInfo_t *pAddrInfo, u8 cmdId, void *cmdPayload);
status_t app_identifyCb(zclIncomingAddrInfo_t *pAddrInfo, u8 cmdId, void *cmdPayload);
status_t app_sceneCb(zclIncomingAddrInfo_t *pAddrInfo, u8 cmdId, void *cmdPayload);
status_t app_onOffCb(zclIncomingAddrInfo_t *pAddrInfo, u8 cmdId, void *cmdPayload);
status_t app_levelCb(zclIncomingAddrInfo_t *pAddrInfo, u8 cmdId, void *cmdPayload);
status_t app_colorCb(zclIncomingAddrInfo_t *pAddrInfo, u8 cmdId, void *cmdPayload);
void app_identifyStart(u8 endpoint, u16 identifyTime);

/* ui.c */
enum { LED_OFF = 0, LED_RED = 1, LED_GREEN = 2, LED_YELLOW = 3, LED_BLUE = 4, LED_PINK = 5, LED_CYAN = 6, LED_WHITE = 7 };
void ui_init(void);
void ui_task(void);
void ui_ledFlash(u8 color, u8 n1, u8 n2, void (*done)(void));
void ui_powerCycleInit(void);
void app_factoryReset(void);
void app_leaveNetwork(void);

/* app.c */
extern bdb_appCb_t g_appBdbCb;
extern bdb_commissionSetting_t g_bdbCommissionSetting;
void app_leaveCnfHandler(nlme_leave_cnf_t *pLeaveCnf);
void app_leaveIndHandler(nlme_leave_ind_t *pLeaveInd);
bool app_nwkUpdateIndicateHandler(nwkCmd_nwkUpdate_t *pNwkUpdate);
void app_nwkStatusIndHandler(zdo_nwk_status_ind_t *pNwkStatusInd);
s32 app_softResetCb(void *arg);
