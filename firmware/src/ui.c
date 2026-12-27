/********************************************************************************************************
 * @file    ui.c
 *
 * @brief   Buttons, indicator LED and power-cycle functions, following the stock GL-C-011P manual:
 *
 *   OPT short press   : next mode (LED colour shows the mode). The new mode is applied 3 s after the
 *                       last press: settings saved, the controller leaves the network and restarts,
 *                       then joins again (permit join on) and is interviewed as the new device type.
 *   OPT hold > 5 s    : toggle power-on state; light blue flashes 3x = lights on at power-up,
 *                       4x = lights off at power-up.
 *   Reset 1x          : next PWM frequency 1000 -> 2000 -> 4000 -> 8000 -> 600 -> 800 Hz,
 *                       pink flashes 1..6 = 600/800/1000/2000/4000/8000 Hz.
 *   Reset 2x          : find & bind (target, 180 s)
 *   Reset 3x          : Touchlink (target)
 *   Reset 4x          : leave the network
 *   Reset hold > 5 s  : factory reset: flashes 3x then 4x in the mode colour, back to RGBCCT.
 *   Power on/off 3x   : Touchlink, 4x: leave the network, 5x or more: factory reset.
 *******************************************************************************************************/
#include "app.h"

#define DEBOUNCE_US         (30 * 1000)
#define MULTI_CLICK_US      (600 * 1000)
#define LONG_PRESS_US       (5 * 1000 * 1000)
#define MODE_APPLY_MS       3000
#define POWER_CNT_TIMEOUT   4000        /* ms of uptime after which power cycles stop counting */

static const u8 g_modeLed[MODE_NUM] = {
    LED_WHITE,  /* RGBCCT */
    LED_YELLOW, /* RGBW */
    LED_BLUE,   /* RGB */
    LED_GREEN,  /* CCT */
    LED_RED,    /* Dimmer */
    LED_PINK,   /* 2xCCT (new) */
};

/* ------------------------------------------------------------------------------------------------
 * Indicator LED
 */
static u8 g_ledColor = LED_OFF;     /* steady colour */
static u8 g_pendingMode;
static ev_timer_event_t *g_modeTimer = NULL;

/* The three indicator pins; which one is red, green or blue comes from g_cfg.ledMap
 * (GL-C-011P stock 0x29: R = PB1, G = PA0, B = PA1; older GL-C-002P stock: R = PA0, G = PA1, B = PB1). */
static const u32 g_ledPinTab[3] = { LED_R_PIN, LED_G_PIN, LED_B_PIN };

static void led_pin(u8 idx, bool on)
{
#if LED_ACTIVE_LOW
    drv_gpio_write(g_ledPinTab[idx], !on);
#else
    drv_gpio_write(g_ledPinTab[idx], on);
#endif
}

static void led_write(u8 c)
{
    u8 m = g_cfg.ledMap;
    led_pin(m & 3, (c & LED_RED) != 0);
    led_pin((m >> 2) & 3, (c & LED_GREEN) != 0);
    led_pin((m >> 4) & 3, (c & LED_BLUE) != 0);
}

typedef struct {
    ev_timer_event_t *timer;
    void (*done)(void);
    u8 color;
    u8 cnt[2];
    u8 group;
    bool lit;
} led_flash_t;

static led_flash_t g_flash;

static s32 led_flashCb(void *arg)
{
    led_flash_t *f = &g_flash;

    if (!f->lit) {
        if (f->cnt[f->group] == 0) {
            if (f->group == 0 && f->cnt[1]) {
                f->group = 1;           /* pause between the two groups */
                led_write(LED_OFF);
                return 1000;
            }
            f->timer = NULL;
            led_write(g_ledColor);
            if (f->done) {
                void (*cb)(void) = f->done;
                f->done = NULL;
                cb();
            }
            return -1;
        }
        f->cnt[f->group]--;
        f->lit = TRUE;
        led_write(f->color);
        return 250;
    }
    f->lit = FALSE;
    led_write(LED_OFF);
    return 250;
}

/* Flash 'color' n1 times, pause, n2 times, then back to the steady colour and call done(). */
void ui_ledFlash(u8 color, u8 n1, u8 n2, void (*done)(void))
{
    if (g_flash.timer) {
        TL_ZB_TIMER_CANCEL(&g_flash.timer);
    }
    g_flash.color = color;
    g_flash.cnt[0] = n1;
    g_flash.cnt[1] = n2;
    g_flash.group = 0;
    g_flash.lit = FALSE;
    g_flash.done = done;
    led_write(LED_OFF);
    g_flash.timer = TL_ZB_TIMER_SCHEDULE(led_flashCb, NULL, 300);
}

static void led_steady(u8 c)
{
    g_ledColor = c;
    if (!g_flash.timer) {
        led_write(c);
    }
}

/* ------------------------------------------------------------------------------------------------
 * Actions
 */
static s32 mode_applyCb(void *arg)
{
    g_modeTimer = NULL;
    if (g_pendingMode != g_cfg.mode) {
        u8 prev = g_cfg.mode;
        g_cfg.mode = g_pendingMode;
        cfg_save();
        cfg_modeTrialStart(prev);   /* falls back to 'prev' if the new mode keeps resetting the chip */
        /* Like the stock firmware: leave the network so the coordinator sees a new device type
         * when it joins again (the leave confirm restarts the controller, which then searches for a
         * network to join; permit join must be on). Endpoints are built at start-up. */
        if (zb_isDeviceJoinedNwk()) {
            app_leaveNetwork();
            TL_ZB_TIMER_SCHEDULE(app_softResetCb, NULL, 5 * 1000);  /* fallback if no confirm */
        } else {
            SYSTEM_RESET();
        }
    }
    return -1;
}

static void opt_shortPress(void)
{
    g_pendingMode = (g_pendingMode + 1) % MODE_NUM;
    led_steady(g_modeLed[g_pendingMode]);
    if (g_modeTimer) {
        TL_ZB_TIMER_CANCEL(&g_modeTimer);
    }
    g_modeTimer = TL_ZB_TIMER_SCHEDULE(mode_applyCb, NULL, MODE_APPLY_MS);
}

static void opt_longPress(void)
{
    /* toggle power-on state of every light */
    bool toOn = (g_eps[0].a.startUpOnOff != ZCL_START_UP_ONOFF_SET_ONOFF_TO_ON);
    for (u8 i = 0; i < g_numEps; i++) {
        g_eps[i].a.startUpOnOff = toOn ? ZCL_START_UP_ONOFF_SET_ONOFF_TO_ON : ZCL_START_UP_ONOFF_SET_ONOFF_TO_OFF;
    }
    ep_attrsSave();
    ui_ledFlash(LED_CYAN, toOn ? 3 : 4, 0, NULL);
}

static void rst_freqNext(void)
{
    g_cfg.freqIdx = (g_cfg.freqIdx + 1) % PWM_FREQ_NUM;
    hw_pwmSetFreq(g_cfg.freqIdx);
    cfg_save();
    ui_ledFlash(LED_PINK, g_cfg.freqIdx + 1, 0, NULL);
}

static s32 findBindStartCb(void *arg)
{
    bdb_findAndBindStart(BDB_COMMISSIONING_ROLE_TARGET);
    return -1;
}

static void rst_clicks(u8 n)
{
    switch (n) {
    case 1:
        rst_freqNext();
        break;
    case 2:
        if (zb_isDeviceJoinedNwk()) {
            ui_ledFlash(g_ledColor, 2, 0, NULL);
            TL_ZB_TIMER_SCHEDULE(findBindStartCb, NULL, 100);
        }
        break;
    case 3:
        ui_ledFlash(g_ledColor, 3, 0, NULL);
        bdb_networkTouchLinkStart(BDB_COMMISSIONING_ROLE_TARGET);
        break;
    case 4:
        ui_ledFlash(g_ledColor, 4, 0, NULL);
        app_leaveNetwork();
        break;
    default:
        break;
    }
}

static void factoryReset_do(void)
{
    g_cfg.mode = MODE_RGBCCT;
    g_cfg.freqIdx = PWM_FREQ_DEFAULT_IDX;
    cfg_save();
    cfg_modeTrialEnd();
    zb_factoryReset();
    TL_ZB_TIMER_SCHEDULE(app_softResetCb, NULL, 500);
}

void app_factoryReset(void)
{
    ui_ledFlash(g_modeLed[g_cfg.mode], 3, 4, factoryReset_do);
}

void app_leaveNetwork(void)
{
    if (zb_isDeviceJoinedNwk()) {
        nlme_leave_req_t req;
        memset(&req, 0, sizeof(req));
        req.removeChildren = 0;
        req.rejoin = 0;
        zb_nlmeLeaveReq(&req);
    }
}

/* ------------------------------------------------------------------------------------------------
 * Buttons
 */
typedef struct {
    u32 pin;
    u32 changeTick;     /* last raw change, for debouncing */
    u32 pressTick;
    u32 releaseTick;
    u8  raw;
    u8  pressed;
    u8  clicks;
    u8  longDone;
} button_t;

static button_t g_btn[2];
#define BTN_OPT     0
#define BTN_RST     1

static void btn_poll(button_t *b, u8 id)
{
    u8 raw = !drv_gpio_read(b->pin);    /* active low */

    if (raw != b->raw) {
        b->raw = raw;
        b->changeTick = clock_time();
        return;
    }
    if (raw != b->pressed && clock_time_exceed(b->changeTick, DEBOUNCE_US)) {
        b->pressed = raw;
        if (raw) {
            b->pressTick = clock_time();
            b->longDone = 0;
        } else {
            b->releaseTick = clock_time();
            if (!b->longDone) {
                if (id == BTN_OPT) {
                    opt_shortPress();
                } else {
                    b->clicks++;
                }
            }
        }
    }
    if (b->pressed && !b->longDone && clock_time_exceed(b->pressTick, LONG_PRESS_US)) {
        b->longDone = 1;
        b->clicks = 0;
        if (id == BTN_OPT) {
            opt_longPress();
        } else {
            app_factoryReset();
        }
    }
    if (!b->pressed && b->clicks && clock_time_exceed(b->releaseTick, MULTI_CLICK_US)) {
        u8 n = b->clicks;
        b->clicks = 0;
        rst_clicks(n);
    }
}

void ui_task(void)
{
    btn_poll(&g_btn[BTN_OPT], BTN_OPT);
    btn_poll(&g_btn[BTN_RST], BTN_RST);
}

void ui_init(void)
{
    memset(g_btn, 0, sizeof(g_btn));
    g_btn[BTN_OPT].pin = BTN_OPT_PIN;
    g_btn[BTN_RST].pin = BTN_RST_PIN;
    g_pendingMode = g_cfg.mode;
    led_steady(g_modeLed[g_cfg.mode]);
}

/* ------------------------------------------------------------------------------------------------
 * Power-cycle counting (NV, cleared once the controller has been on for 4 s)
 */
static u8 g_powerCnt = 0;

static void powerCnt_save(void)
{
#if NV_ENABLE
    nv_flashWriteNew(1, NV_MODULE_APP, NV_ITEM_APP_POWER_CNT, 1, &g_powerCnt);
#endif
}

static s32 powerCnt_timerCb(void *arg)
{
    u8 n = g_powerCnt;

    g_powerCnt = 0;
    powerCnt_save();
    if (n >= 5) {
        app_factoryReset();
    } else if (n == 4) {
        ui_ledFlash(g_ledColor, 4, 0, NULL);
        app_leaveNetwork();
    } else if (n == 3) {
        ui_ledFlash(g_ledColor, 3, 0, NULL);
        bdb_networkTouchLinkStart(BDB_COMMISSIONING_ROLE_TARGET);
    }
    return -1;
}

void ui_powerCycleInit(void)
{
#if NV_ENABLE
    if (nv_flashReadNew(1, NV_MODULE_APP, NV_ITEM_APP_POWER_CNT, 1, &g_powerCnt) != NV_SUCC) {
        g_powerCnt = 0;
    }
#endif
    if (g_powerCnt < 0xFF) {
        g_powerCnt++;
    }
    powerCnt_save();
    TL_ZB_TIMER_SCHEDULE(powerCnt_timerCb, NULL, POWER_CNT_TIMEOUT);
}
