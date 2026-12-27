/********************************************************************************************************
 * @file    zcl_light.c
 *
 * @brief   ZCL command handling (on/off, level, colour, scenes, identify) for every light endpoint,
 *          with one transition engine per endpoint (100 ms ticks).
 *******************************************************************************************************/
#include "app.h"

#define TICK_MS             100
#define HUE_WRAP            0x10000     /* enhanced hue range */
#define XY_MAX              0xFEFF
#define DEFAULT_MOVE_RATE   50          /* level units per second when the rate is 0xFF */

/* ------------------------------------------------------------------------------------------------
 * Value access for the transition engine
 */
static s32 an_get(light_ep_t *L, u8 k)
{
    ep_attrs_t *a = &L->a;
    switch (k) {
    case AN_LEVEL: return a->curLevel;
    case AN_HUE:   return a->enhHue;
    case AN_SAT:   return a->sat;
    case AN_X:     return a->x;
    case AN_Y:     return a->y;
    default:       return a->ct;
    }
}

static void an_limits(light_ep_t *L, u8 k, s32 *lo, s32 *hi)
{
    switch (k) {
    case AN_LEVEL: *lo = L->a.minLevel; *hi = L->a.maxLevel; break;
    case AN_SAT:   *lo = 0; *hi = ZCL_COLOR_ATTR_SATURATION_MAX; break;
    case AN_X:
    case AN_Y:     *lo = 0; *hi = XY_MAX; break;
    case AN_CT:    *lo = L->a.ctMin; *hi = L->a.ctMax; break;
    default:       *lo = 0; *hi = HUE_WRAP - 1; break;
    }
}

static void an_set(light_ep_t *L, u8 k, s32 v)
{
    ep_attrs_t *a = &L->a;
    s32 lo, hi;

    if (k == AN_HUE) {
        a->enhHue = (u16)(v & 0xFFFF);
        a->hue = (a->enhHue >> 8) > ZCL_COLOR_ATTR_HUE_MAX ? ZCL_COLOR_ATTR_HUE_MAX : (u8)(a->enhHue >> 8);
        return;
    }
    an_limits(L, k, &lo, &hi);
    if (v < lo) v = lo;
    if (v > hi) v = hi;
    switch (k) {
    case AN_LEVEL: a->curLevel = (u8)v; break;
    case AN_SAT:   a->sat = (u8)v; break;
    case AN_X:     a->x = (u16)v; break;
    case AN_Y:     a->y = (u16)v; break;
    default:       a->ct = (u16)v; break;
    }
}

/* A transition is running on slot k (FALSE if the endpoint has no such slot). */
static bool an_busy(light_ep_t *L, u8 k)
{
    return (k < L->anNum) && L->an[k].remain;
}

static void an_updateRemaining(light_ep_t *L)
{
    u16 c = 0;
    for (u8 k = AN_LEVEL + 1; k < L->anNum; k++) {       /* every colour slot */
        u16 r = L->an[k].remain;
        if (r != 0xFFFF && r > c) {
            c = r;
        }
    }
    u16 lr = L->anNum ? L->an[AN_LEVEL].remain : 0;
    L->a.remainingTime = (lr == 0xFFFF) ? 0 : (u16)((lr + ANIM_TICKS_PER_DS - 1) / ANIM_TICKS_PER_DS);
    L->a.colorRemainingTime = (u16)((c + ANIM_TICKS_PER_DS - 1) / ANIM_TICKS_PER_DS);
}

static void light_changed(light_ep_t *L)
{
    light_render(L);
    g_attrsDirty = TRUE;
}

static s32 an_timerCb(void *arg)
{
    light_ep_t *L = (light_ep_t *)arg;
    bool active = FALSE;

    for (u8 k = 0; k < L->anNum; k++) {
        anim_t *an = &L->an[k];
        if (!an->remain) {
            continue;
        }
        if (an->remain == 0xFFFF) {
            /* continuous move: hue wraps, others stop at the limit (target) */
            an->cur += an->step;
            if (k == AN_HUE) {
                an->cur &= (HUE_WRAP << 8) - 1;     /* keep a colour loop from overflowing */
            } else {
                s32 t = an->target << 8;
                if ((an->step > 0 && an->cur >= t) || (an->step < 0 && an->cur <= t)) {
                    an->cur = t;
                    an->remain = 0;
                }
            }
        } else {
            /* timed move: eased (smootherstep) from start to target, like ESPHome's transitions */
            an->remain--;
            if (an->remain) {
                u32 p = ((u32)(an->total - an->remain) << 12) / an->total;     /* Q12 progress */
                s32 e = (s32)ease_q12(p);
                s32 d = (an->target << 8) - an->start;
                an->cur = an->start + (d >> 12) * e + (((d & 0xFFF) * e) >> 12);
            } else {
                an->cur = an->target << 8;
            }
        }
        an_set(L, k, (an->cur + 128) >> 8);
        if (an->remain) {
            active = TRUE;
        }
    }

    if (L->levelWithOnOff && !an_busy(L, AN_LEVEL)) {
        L->levelWithOnOff = FALSE;
        if (L->a.curLevel <= L->a.minLevel) {
            light_onOffSet(L, ZCL_CMD_ONOFF_OFF);
        }
    }
    an_updateRemaining(L);
    light_changed(L);

    if (!active) {
        L->animTimer = NULL;
        return -1;
    }
    return 0;
}

static void an_kick(light_ep_t *L)
{
    an_updateRemaining(L);
    if (!L->animTimer) {
        L->animTimer = TL_ZB_TIMER_SCHEDULE(an_timerCb, L, ANIM_TICK_MS);
    }
}

static void an_stop(light_ep_t *L, u8 k)
{
    if (k >= L->anNum) {
        return;
    }
    L->an[k].remain = 0;
}

/* Move value k to 'target' in 'time' tenths of a second. */
static void an_moveTo(light_ep_t *L, u8 k, s32 target, u16 time)
{
    if (k >= L->anNum) {        /* no slot (endpoint without this colour feature): set directly */
        an_set(L, k, target);
        return;
    }
    anim_t *an = &L->an[k];
    s32 cur = an_get(L, k);
    s32 cur8 = an->remain ? an->cur : (cur << 8);   /* a new command continues from where a fade is now */

    /* the endpoint's default transition is the minimum fade for every change */
    if (time == 0xFFFF || time < L->a.onOffTransition) {
        time = L->a.onOffTransition;
    }
    if (time == 0 || target == cur) {
        an->remain = 0;
        an_set(L, k, target);
        return;
    }
    an->cur = cur8;
    an->start = an->cur;
    an->target = target;
    if (time > 0xFFFE / ANIM_TICKS_PER_DS) {
        time = 0xFFFE / ANIM_TICKS_PER_DS;
    }
    an->total = time * ANIM_TICKS_PER_DS;
    an->remain = an->total;
    an_kick(L);
}

/* Continuous move at 'rate' units per second (signed) until the limit. */
static void an_move(light_ep_t *L, u8 k, s32 rate)
{
    if (k >= L->anNum) {
        return;
    }
    anim_t *an = &L->an[k];
    s32 lo, hi;

    if (rate == 0) {
        an->remain = 0;
        return;
    }
    an_limits(L, k, &lo, &hi);
    an->cur = an_get(L, k) << 8;
    an->target = (rate > 0) ? hi : lo;
    an->step = (rate << 8) / (1000 / ANIM_TICK_MS);
    if (an->step == 0) {
        an->step = (rate > 0) ? 1 : -1;
    }
    an->remain = 0xFFFF;
    an_kick(L);
}

static void an_moveToClamped(light_ep_t *L, u8 k, s32 target, u16 time)
{
    s32 lo, hi;
    an_limits(L, k, &lo, &hi);
    if (target < lo) target = lo;
    if (target > hi) target = hi;
    an_moveTo(L, k, target, time);
}

void light_animStopAll(light_ep_t *L)
{
    for (u8 k = 0; k < L->anNum; k++) {
        an_stop(L, k);
    }
    an_updateRemaining(L);
}

/* ------------------------------------------------------------------------------------------------
 * On/Off
 */
void light_onOffSet(light_ep_t *L, u8 cmd)
{
    ep_attrs_t *a = &L->a;
    bool wasOn = a->onOff;
    bool on;

    if (cmd == ZCL_CMD_ONOFF_ON) {
        on = TRUE;
    } else if (cmd == ZCL_CMD_ONOFF_OFF) {
        on = FALSE;
    } else if (cmd == ZCL_CMD_ONOFF_TOGGLE) {
        on = !a->onOff;
    } else {
        return;
    }
    if (on) {
        a->globalSceneControl = TRUE;
        a->onOff = ZCL_ONOFF_STATUS_ON;
        if (a->onTime == 0) {
            a->offWaitTime = 0;
        }
    } else {
        a->onOff = ZCL_ONOFF_STATUS_OFF;
        a->onTime = 0;
        /* turning off stops a running effect, as in ESPHome (otherwise breathe would carry on at full) */
        if (L->breatheActive) {
            light_breatheStop(L);
        }
        if (L->blinkTimer || L->blinkDark) {
            light_blinkStop(L);
        }
    }
    a->sceneValid = FALSE;
    /* Fade only on a real change: Home Assistant repeats On with every colour command, and restarting
     * the fade on a light that is already on made it blink (v14). */
    if (a->onOffTransition && on != wasOn) {
        if (!L->fadeTimer) {
            /* start the fade from the current output: snap first so the fade begins where it is */
            L->fade = on ? 0 : FADE_ONE;
        }
        light_fadeTo(L, on, a->onOffTransition);    /* a running fade reverses from where it is */
    }
    light_changed(L);
}

static s32 onTimedOffTimerCb(void *arg)
{
    light_ep_t *L = (light_ep_t *)arg;
    ep_attrs_t *a = &L->a;

    if (a->onOff && a->onTime) {
        a->onTime--;
        if (!a->onTime) {
            a->offWaitTime = 0;
            light_onOffSet(L, ZCL_CMD_ONOFF_OFF);
        }
    }
    if (!a->onOff && a->offWaitTime) {
        a->offWaitTime--;
    }
    if (a->onTime || a->offWaitTime) {
        return 0;
    }
    L->timedOffTimer = NULL;
    return -1;
}

static void onWithTimedOff(light_ep_t *L, zcl_onoff_onWithTimeOffCmd_t *cmd)
{
    ep_attrs_t *a = &L->a;

    if (cmd->onOffCtrl.bits.acceptOnlyWhenOn && !a->onOff) {
        return;
    }
    if (a->offWaitTime && !a->onOff) {
        a->offWaitTime = min2(a->offWaitTime, cmd->offWaitTime);
    } else {
        a->onTime = max2(a->onTime, cmd->onTime);
        a->offWaitTime = cmd->offWaitTime;
        light_onOffSet(L, ZCL_CMD_ONOFF_ON);
    }
    if (a->onTime < 0xFFFF && a->offWaitTime < 0xFFFF && (a->onTime || a->offWaitTime)) {
        if (L->timedOffTimer) {
            TL_ZB_TIMER_CANCEL(&L->timedOffTimer);
        }
        L->timedOffTimer = TL_ZB_TIMER_SCHEDULE(onTimedOffTimerCb, L, TICK_MS);
    }
}

status_t app_onOffCb(zclIncomingAddrInfo_t *pAddrInfo, u8 cmdId, void *cmdPayload)
{
    light_ep_t *L = ep_get(pAddrInfo->dstEp);
    if (!L) {
        return ZCL_STA_SUCCESS;
    }
    switch (cmdId) {
    case ZCL_CMD_ONOFF_ON:
    case ZCL_CMD_ONOFF_OFF:
    case ZCL_CMD_ONOFF_TOGGLE:
        light_onOffSet(L, cmdId);
        break;
    case ZCL_CMD_OFF_WITH_EFFECT:
        L->a.globalSceneControl = FALSE;
        light_onOffSet(L, ZCL_CMD_ONOFF_OFF);
        break;
    case ZCL_CMD_ON_WITH_RECALL_GLOBAL_SCENE:
        L->a.globalSceneControl = TRUE;
        light_onOffSet(L, ZCL_CMD_ONOFF_ON);
        break;
    case ZCL_CMD_ON_WITH_TIMED_OFF:
        onWithTimedOff(L, (zcl_onoff_onWithTimeOffCmd_t *)cmdPayload);
        break;
    default:
        break;
    }
    return ZCL_STA_SUCCESS;
}

/* ------------------------------------------------------------------------------------------------
 * Level
 */
static void level_prepareWithOnOff(light_ep_t *L, bool up)
{
    if (up && !L->a.onOff) {
        /* coming on from off: start from the minimum level */
        L->a.curLevel = L->a.minLevel;
        light_onOffSet(L, ZCL_CMD_ONOFF_ON);
    }
}

status_t app_levelCb(zclIncomingAddrInfo_t *pAddrInfo, u8 cmdId, void *cmdPayload)
{
    light_ep_t *L = ep_get(pAddrInfo->dstEp);
    if (!L) {
        return ZCL_STA_SUCCESS;
    }
    bool withOnOff = (cmdId >= ZCL_CMD_LEVEL_MOVE_TO_LEVEL_WITH_ON_OFF && cmdId <= ZCL_CMD_LEVEL_STOP_WITH_ON_OFF);

    switch (cmdId) {
    case ZCL_CMD_LEVEL_MOVE_TO_LEVEL:
    case ZCL_CMD_LEVEL_MOVE_TO_LEVEL_WITH_ON_OFF: {
        moveToLvl_t *cmd = (moveToLvl_t *)cmdPayload;
        s32 target = cmd->level;
        if (withOnOff) {
            level_prepareWithOnOff(L, target > L->a.minLevel);
        }
        L->levelWithOnOff = withOnOff;
        an_moveToClamped(L, AN_LEVEL, target,
                         cmd->transitionTime);
        if (withOnOff && !an_busy(L, AN_LEVEL)) {
            L->levelWithOnOff = FALSE;
            if (target <= L->a.minLevel) {
                light_onOffSet(L, ZCL_CMD_ONOFF_OFF);
            }
        }
        break;
    }
    case ZCL_CMD_LEVEL_MOVE:
    case ZCL_CMD_LEVEL_MOVE_WITH_ON_OFF: {
        move_t *cmd = (move_t *)cmdPayload;
        s32 rate = (cmd->rate == 0xFF) ? DEFAULT_MOVE_RATE : cmd->rate;
        bool up = (cmd->moveMode == LEVEL_MOVE_UP);
        if (withOnOff) {
            level_prepareWithOnOff(L, up);
        }
        L->levelWithOnOff = withOnOff && !up;
        an_move(L, AN_LEVEL, up ? rate : -rate);
        break;
    }
    case ZCL_CMD_LEVEL_STEP:
    case ZCL_CMD_LEVEL_STEP_WITH_ON_OFF: {
        step_t *cmd = (step_t *)cmdPayload;
        bool up = (cmd->stepMode == LEVEL_STEP_UP);
        if (withOnOff) {
            level_prepareWithOnOff(L, up);
        }
        s32 target = (s32)L->a.curLevel + (up ? cmd->stepSize : -(s32)cmd->stepSize);
        L->levelWithOnOff = withOnOff && !up;
        an_moveToClamped(L, AN_LEVEL, target,
                         cmd->transitionTime);
        if (L->levelWithOnOff && !an_busy(L, AN_LEVEL)) {
            L->levelWithOnOff = FALSE;
            if (L->a.curLevel <= L->a.minLevel) {
                light_onOffSet(L, ZCL_CMD_ONOFF_OFF);
            }
        }
        break;
    }
    case ZCL_CMD_LEVEL_STOP:
    case ZCL_CMD_LEVEL_STOP_WITH_ON_OFF:
        an_stop(L, AN_LEVEL);
        L->levelWithOnOff = FALSE;
        break;
    default:
        break;
    }
    an_updateRemaining(L);
    light_changed(L);
    return ZCL_STA_SUCCESS;
}

/* ------------------------------------------------------------------------------------------------
 * Colour
 */
static void color_setMode(light_ep_t *L, u8 mode, bool enhanced)
{
    L->a.colorMode = mode;
    L->a.enhColorMode = enhanced ? ZCL_ENHANCED_COLOR_MODE_CURRENT_HUE_SATURATION : mode;
}

static void color_loopStop(light_ep_t *L)
{
    if (L->a.loopActive) {
        L->a.loopActive = 0;
        an_stop(L, AN_HUE);
    }
}

static void color_stopOthers(light_ep_t *L, u8 mode)
{
    if (mode != ZCL_COLOR_MODE_CURRENT_HUE_SATURATION) {
        color_loopStop(L);
        an_stop(L, AN_HUE);
        an_stop(L, AN_SAT);
    }
    if (mode != ZCL_COLOR_MODE_CURRENT_X_Y) {
        an_stop(L, AN_X);
        an_stop(L, AN_Y);
    }
    if (mode != ZCL_COLOR_MODE_COLOR_TEMPERATURE_MIREDS) {
        an_stop(L, AN_CT);
    }
}

/* Hue move with a ZCL direction; 'target' and the current hue are 0..65535. */
static void hue_moveTo(light_ep_t *L, u16 target, u8 dir, u16 time)
{
    s32 cur = L->a.enhHue;
    s32 d = (s32)target - cur;

    if (d > 32767) d -= HUE_WRAP;
    if (d < -32768) d += HUE_WRAP;          /* d is now the shortest way */
    switch (dir) {
    case COLOR_CTRL_DIRECTION_LONGEST_DISTANCE:
        if (d > 0) d -= HUE_WRAP; else if (d < 0) d += HUE_WRAP;
        break;
    case COLOR_CTRL_DIRECTION_UP:
        if (d < 0) d += HUE_WRAP;
        break;
    case COLOR_CTRL_DIRECTION_DOWN:
        if (d > 0) d -= HUE_WRAP;
        break;
    default:
        break;
    }
    an_moveTo(L, AN_HUE, cur + d, time);     /* target may lie outside 0..65535, an_set wraps */
}

static void hue_move(light_ep_t *L, u8 moveMode, s32 rate)
{
    if (moveMode == COLOR_CTRL_MOVE_STOP || rate == 0) {
        an_stop(L, AN_HUE);
    } else {
        an_move(L, AN_HUE, (moveMode == COLOR_CTRL_MOVE_DOWN) ? -rate : rate);
    }
}

static void sat_move(light_ep_t *L, u8 moveMode, s32 rate)
{
    if (moveMode == COLOR_CTRL_MOVE_STOP || rate == 0) {
        an_stop(L, AN_SAT);
    } else {
        an_move(L, AN_SAT, (moveMode == COLOR_CTRL_MOVE_DOWN) ? -rate : rate);
    }
}

static void loop_set(light_ep_t *L, zcl_colorCtrlColorLoopSetCmd_t *cmd)
{
    ep_attrs_t *a = &L->a;

    if (cmd->updateFlags.bits.direction) {
        a->loopDir = cmd->direction;
    }
    if (cmd->updateFlags.bits.time) {
        a->loopTime = cmd->time ? cmd->time : 1;
    }
    if (cmd->updateFlags.bits.startHue) {
        a->loopStartHue = cmd->startHue;
    }
    if (cmd->updateFlags.bits.action) {
        if (cmd->action == COLOR_LOOP_SET_DEACTION) {
            if (a->loopActive) {
                color_loopStop(L);
                an_set(L, AN_HUE, a->loopStoredHue);
            }
            return;
        }
        color_stopOthers(L, ZCL_COLOR_MODE_CURRENT_HUE_SATURATION);
        color_setMode(L, ZCL_COLOR_MODE_CURRENT_HUE_SATURATION, TRUE);
        a->loopStoredHue = a->enhHue;
        if (cmd->action == COLOR_LOOP_SET_ACTION_FROM_COLOR_LOOP_START_ENHANCED_HUE) {
            an_set(L, AN_HUE, a->loopStartHue);
        }
        a->loopActive = 1;
    }
    if (a->loopActive) {
        /* one full turn in loopTime seconds */
        s32 rate = HUE_WRAP / a->loopTime;
        an_move(L, AN_HUE, a->loopDir ? rate : -rate);
    }
}

static void ct_limits(u16 *lo, u16 *hi, u16 cmdMin, u16 cmdMax, light_ep_t *L)
{
    *lo = (cmdMin && cmdMin > L->a.ctMin) ? cmdMin : L->a.ctMin;
    *hi = (cmdMax && cmdMax < L->a.ctMax) ? cmdMax : L->a.ctMax;
}

status_t app_colorCb(zclIncomingAddrInfo_t *pAddrInfo, u8 cmdId, void *cmdPayload)
{
    light_ep_t *L = ep_get(pAddrInfo->dstEp);
    zcl_colorCtrl_cmdPayload_t *p = (zcl_colorCtrl_cmdPayload_t *)cmdPayload;

    if (!L) {
        return ZCL_STA_SUCCESS;
    }
    u16 caps = L->a.colorCaps;
    bool hsOk = (caps & ZCL_COLOR_CAPABILITIES_BIT_HUE_SATURATION) != 0;
    bool xyOk = (caps & ZCL_COLOR_CAPABILITIES_BIT_X_Y_ATTRIBUTES) != 0;
    bool ctOk = (caps & ZCL_COLOR_CAPABILITIES_BIT_COLOR_TEMPERATURE) != 0;

    switch (cmdId) {
    case ZCL_CMD_LIGHT_COLOR_CONTROL_MOVE_TO_HUE:
    case ZCL_CMD_LIGHT_COLOR_CONTROL_MOVE_HUE:
    case ZCL_CMD_LIGHT_COLOR_CONTROL_STEP_HUE:
    case ZCL_CMD_LIGHT_COLOR_CONTROL_MOVE_TO_SATURATION:
    case ZCL_CMD_LIGHT_COLOR_CONTROL_MOVE_SATURATION:
    case ZCL_CMD_LIGHT_COLOR_CONTROL_STEP_SATURATION:
    case ZCL_CMD_LIGHT_COLOR_CONTROL_MOVE_TO_HUE_AND_SATURATION:
    case ZCL_CMD_LIGHT_COLOR_CONTROL_ENHANCED_MOVE_TO_HUE:
    case ZCL_CMD_LIGHT_COLOR_CONTROL_ENHANCED_MOVE_HUE:
    case ZCL_CMD_LIGHT_COLOR_CONTROL_ENHANCED_STEP_HUE:
    case ZCL_CMD_LIGHT_COLOR_CONTROL_ENHANCED_MOVE_TO_HUE_AND_SATURATION:
    case ZCL_CMD_LIGHT_COLOR_CONTROL_COLOR_LOOP_SET:
        if (!hsOk) {
            return ZCL_STA_UNSUP_CLUSTER_COMMAND;
        }
        break;
    case ZCL_CMD_LIGHT_COLOR_CONTROL_MOVE_TO_COLOR:
    case ZCL_CMD_LIGHT_COLOR_CONTROL_MOVE_COLOR:
    case ZCL_CMD_LIGHT_COLOR_CONTROL_STEP_COLOR:
        if (!xyOk) {
            return ZCL_STA_UNSUP_CLUSTER_COMMAND;
        }
        break;
    case ZCL_CMD_LIGHT_COLOR_CONTROL_MOVE_TO_COLOR_TEMPERATURE:
    case ZCL_CMD_LIGHT_COLOR_CONTROL_MOVE_COLOR_TEMPERATURE:
    case ZCL_CMD_LIGHT_COLOR_CONTROL_STEP_COLOR_TEMPERATURE:
        if (!ctOk) {
            return ZCL_STA_UNSUP_CLUSTER_COMMAND;
        }
        break;
    default:
        break;
    }

    switch (cmdId) {
    /* --- hue / saturation --- */
    case ZCL_CMD_LIGHT_COLOR_CONTROL_MOVE_TO_HUE:
        color_stopOthers(L, ZCL_COLOR_MODE_CURRENT_HUE_SATURATION);
        color_loopStop(L);
        color_setMode(L, ZCL_COLOR_MODE_CURRENT_HUE_SATURATION, FALSE);
        hue_moveTo(L, (u16)p->moveToHue.hue << 8, p->moveToHue.direction, p->moveToHue.transitionTime);
        break;
    case ZCL_CMD_LIGHT_COLOR_CONTROL_ENHANCED_MOVE_TO_HUE:
        color_stopOthers(L, ZCL_COLOR_MODE_CURRENT_HUE_SATURATION);
        color_loopStop(L);
        color_setMode(L, ZCL_COLOR_MODE_CURRENT_HUE_SATURATION, TRUE);
        hue_moveTo(L, p->enhancedMoveToHue.enhancedHue, p->enhancedMoveToHue.direction, p->enhancedMoveToHue.transitionTime);
        break;
    case ZCL_CMD_LIGHT_COLOR_CONTROL_MOVE_HUE:
        color_stopOthers(L, ZCL_COLOR_MODE_CURRENT_HUE_SATURATION);
        color_loopStop(L);
        color_setMode(L, ZCL_COLOR_MODE_CURRENT_HUE_SATURATION, FALSE);
        hue_move(L, p->moveHue.moveMode, (s32)p->moveHue.rate << 8);
        break;
    case ZCL_CMD_LIGHT_COLOR_CONTROL_ENHANCED_MOVE_HUE:
        color_stopOthers(L, ZCL_COLOR_MODE_CURRENT_HUE_SATURATION);
        color_loopStop(L);
        color_setMode(L, ZCL_COLOR_MODE_CURRENT_HUE_SATURATION, TRUE);
        hue_move(L, p->enhancedMoveHue.moveMode, p->enhancedMoveHue.rate);
        break;
    case ZCL_CMD_LIGHT_COLOR_CONTROL_STEP_HUE: {
        s32 d = (s32)p->stepHue.stepSize << 8;
        color_stopOthers(L, ZCL_COLOR_MODE_CURRENT_HUE_SATURATION);
        color_loopStop(L);
        color_setMode(L, ZCL_COLOR_MODE_CURRENT_HUE_SATURATION, FALSE);
        an_moveTo(L, AN_HUE, (s32)L->a.enhHue + ((p->stepHue.stepMode == COLOR_CTRL_STEP_MODE_DOWN) ? -d : d),
                  p->stepHue.transitionTime);
        break;
    }
    case ZCL_CMD_LIGHT_COLOR_CONTROL_ENHANCED_STEP_HUE: {
        s32 d = p->enhancedStepHue.stepSize;
        color_stopOthers(L, ZCL_COLOR_MODE_CURRENT_HUE_SATURATION);
        color_loopStop(L);
        color_setMode(L, ZCL_COLOR_MODE_CURRENT_HUE_SATURATION, TRUE);
        an_moveTo(L, AN_HUE, (s32)L->a.enhHue + ((p->enhancedStepHue.stepMode == COLOR_CTRL_STEP_MODE_DOWN) ? -d : d),
                  p->enhancedStepHue.transitionTime);
        break;
    }
    case ZCL_CMD_LIGHT_COLOR_CONTROL_MOVE_TO_SATURATION:
        color_stopOthers(L, ZCL_COLOR_MODE_CURRENT_HUE_SATURATION);
        color_setMode(L, ZCL_COLOR_MODE_CURRENT_HUE_SATURATION, L->a.enhColorMode == ZCL_ENHANCED_COLOR_MODE_CURRENT_HUE_SATURATION);
        an_moveToClamped(L, AN_SAT, p->moveToSaturation.saturation, p->moveToSaturation.transitionTime);
        break;
    case ZCL_CMD_LIGHT_COLOR_CONTROL_MOVE_SATURATION:
        color_stopOthers(L, ZCL_COLOR_MODE_CURRENT_HUE_SATURATION);
        color_setMode(L, ZCL_COLOR_MODE_CURRENT_HUE_SATURATION, L->a.enhColorMode == ZCL_ENHANCED_COLOR_MODE_CURRENT_HUE_SATURATION);
        sat_move(L, p->moveSaturation.moveMode, p->moveSaturation.rate);
        break;
    case ZCL_CMD_LIGHT_COLOR_CONTROL_STEP_SATURATION: {
        s32 d = p->stepSaturation.stepSize;
        color_stopOthers(L, ZCL_COLOR_MODE_CURRENT_HUE_SATURATION);
        color_setMode(L, ZCL_COLOR_MODE_CURRENT_HUE_SATURATION, L->a.enhColorMode == ZCL_ENHANCED_COLOR_MODE_CURRENT_HUE_SATURATION);
        an_moveToClamped(L, AN_SAT, (s32)L->a.sat + ((p->stepSaturation.stepMode == COLOR_CTRL_STEP_MODE_DOWN) ? -d : d),
                         p->stepSaturation.transitionTime);
        break;
    }
    case ZCL_CMD_LIGHT_COLOR_CONTROL_MOVE_TO_HUE_AND_SATURATION:
        color_stopOthers(L, ZCL_COLOR_MODE_CURRENT_HUE_SATURATION);
        color_loopStop(L);
        color_setMode(L, ZCL_COLOR_MODE_CURRENT_HUE_SATURATION, FALSE);
        hue_moveTo(L, (u16)p->moveToHueAndSaturation.hue << 8, COLOR_CTRL_DIRECTION_SHORTEST_DISTANCE,
                   p->moveToHueAndSaturation.transitionTime);
        an_moveToClamped(L, AN_SAT, p->moveToHueAndSaturation.saturation, p->moveToHueAndSaturation.transitionTime);
        break;
    case ZCL_CMD_LIGHT_COLOR_CONTROL_ENHANCED_MOVE_TO_HUE_AND_SATURATION:
        color_stopOthers(L, ZCL_COLOR_MODE_CURRENT_HUE_SATURATION);
        color_loopStop(L);
        color_setMode(L, ZCL_COLOR_MODE_CURRENT_HUE_SATURATION, TRUE);
        hue_moveTo(L, p->enhancedMoveToHueAndSaturation.enhancedHue, COLOR_CTRL_DIRECTION_SHORTEST_DISTANCE,
                   p->enhancedMoveToHueAndSaturation.transitionTime);
        an_moveToClamped(L, AN_SAT, p->enhancedMoveToHueAndSaturation.saturation,
                         p->enhancedMoveToHueAndSaturation.transitionTime);
        break;
    case ZCL_CMD_LIGHT_COLOR_CONTROL_COLOR_LOOP_SET:
        loop_set(L, &p->colorLoopSet);
        break;

    /* --- CIE xy --- */
    case ZCL_CMD_LIGHT_COLOR_CONTROL_MOVE_TO_COLOR:
        color_stopOthers(L, ZCL_COLOR_MODE_CURRENT_X_Y);
        color_setMode(L, ZCL_COLOR_MODE_CURRENT_X_Y, FALSE);
        an_moveToClamped(L, AN_X, p->moveToColor.colorX, p->moveToColor.transitionTime);
        an_moveToClamped(L, AN_Y, p->moveToColor.colorY, p->moveToColor.transitionTime);
        break;
    case ZCL_CMD_LIGHT_COLOR_CONTROL_MOVE_COLOR:
        color_stopOthers(L, ZCL_COLOR_MODE_CURRENT_X_Y);
        color_setMode(L, ZCL_COLOR_MODE_CURRENT_X_Y, FALSE);
        if (p->moveColor.rateX) an_move(L, AN_X, p->moveColor.rateX); else an_stop(L, AN_X);
        if (p->moveColor.rateY) an_move(L, AN_Y, p->moveColor.rateY); else an_stop(L, AN_Y);
        break;
    case ZCL_CMD_LIGHT_COLOR_CONTROL_STEP_COLOR:
        color_stopOthers(L, ZCL_COLOR_MODE_CURRENT_X_Y);
        color_setMode(L, ZCL_COLOR_MODE_CURRENT_X_Y, FALSE);
        an_moveToClamped(L, AN_X, (s32)L->a.x + p->stepColor.stepX, p->stepColor.transitionTime);
        an_moveToClamped(L, AN_Y, (s32)L->a.y + p->stepColor.stepY, p->stepColor.transitionTime);
        break;

    /* --- colour temperature --- */
    case ZCL_CMD_LIGHT_COLOR_CONTROL_MOVE_TO_COLOR_TEMPERATURE:
        color_stopOthers(L, ZCL_COLOR_MODE_COLOR_TEMPERATURE_MIREDS);
        color_setMode(L, ZCL_COLOR_MODE_COLOR_TEMPERATURE_MIREDS, FALSE);
        an_moveToClamped(L, AN_CT, p->moveToColorTemperature.colorTemperature, p->moveToColorTemperature.transitionTime);
        break;
    case ZCL_CMD_LIGHT_COLOR_CONTROL_MOVE_COLOR_TEMPERATURE: {
        zcl_colorCtrlMoveColorTemperatureCmd_t *c = &p->moveColorTemperature;
        color_stopOthers(L, ZCL_COLOR_MODE_COLOR_TEMPERATURE_MIREDS);
        color_setMode(L, ZCL_COLOR_MODE_COLOR_TEMPERATURE_MIREDS, FALSE);
        if (c->moveMode == COLOR_CTRL_MOVE_STOP || c->rate == 0) {
            an_stop(L, AN_CT);
        } else {
            u16 lo, hi;
            ct_limits(&lo, &hi, c->colorTempMinMireds, c->colorTempMaxMireds, L);
            an_move(L, AN_CT, (c->moveMode == COLOR_CTRL_MOVE_DOWN) ? -(s32)c->rate : (s32)c->rate);
            if (AN_CT < L->anNum) {
                L->an[AN_CT].target = (c->moveMode == COLOR_CTRL_MOVE_DOWN) ? lo : hi;
            }
        }
        break;
    }
    case ZCL_CMD_LIGHT_COLOR_CONTROL_STEP_COLOR_TEMPERATURE: {
        zcl_colorCtrlStepColorTemperatureCmd_t *c = &p->stepColorTemperature;
        u16 lo, hi;
        s32 t = (s32)L->a.ct + ((c->stepMode == COLOR_CTRL_STEP_MODE_DOWN) ? -(s32)c->stepSize : (s32)c->stepSize);
        ct_limits(&lo, &hi, c->colorTempMinMireds, c->colorTempMaxMireds, L);
        if (t < lo) t = lo;
        if (t > hi) t = hi;
        color_stopOthers(L, ZCL_COLOR_MODE_COLOR_TEMPERATURE_MIREDS);
        color_setMode(L, ZCL_COLOR_MODE_COLOR_TEMPERATURE_MIREDS, FALSE);
        an_moveTo(L, AN_CT, t, c->transitionTime);
        break;
    }

    case ZCL_CMD_LIGHT_COLOR_CONTROL_STOP_MOVE_STEP:
        for (u8 k = AN_LEVEL + 1; k < L->anNum; k++) {
            if (k == AN_HUE && L->a.loopActive) {
                continue;
            }
            an_stop(L, k);
        }
        break;
    default:
        return ZCL_STA_UNSUP_CLUSTER_COMMAND;
    }
    an_updateRemaining(L);
    light_changed(L);
    return ZCL_STA_SUCCESS;
}

/* ------------------------------------------------------------------------------------------------
 * Scenes: on/off, level and colour of the endpoint (same layout as the Telink sample)
 */
static void scene_store(light_ep_t *L, zcl_sceneEntry_t *s)
{
    ep_attrs_t *a = &L->a;
    u8 n = 0;
    u8 *e = s->extField;

    e[n++] = LO_UINT16(ZCL_CLUSTER_GEN_ON_OFF);
    e[n++] = HI_UINT16(ZCL_CLUSTER_GEN_ON_OFF);
    e[n++] = 1;
    e[n++] = a->onOff;

    e[n++] = LO_UINT16(ZCL_CLUSTER_GEN_LEVEL_CONTROL);
    e[n++] = HI_UINT16(ZCL_CLUSTER_GEN_LEVEL_CONTROL);
    e[n++] = 1;
    e[n++] = a->curLevel;

    if (a->colorCaps) {
        bool xy = (a->colorMode == ZCL_COLOR_MODE_CURRENT_X_Y);
        bool hs = (a->colorMode == ZCL_COLOR_MODE_CURRENT_HUE_SATURATION);
        bool ct = (a->colorMode == ZCL_COLOR_MODE_COLOR_TEMPERATURE_MIREDS);
        u16 hue = a->loopActive ? a->loopStoredHue : a->enhHue;

        e[n++] = LO_UINT16(ZCL_CLUSTER_LIGHTING_COLOR_CONTROL);
        e[n++] = HI_UINT16(ZCL_CLUSTER_LIGHTING_COLOR_CONTROL);
        e[n++] = 13;
        e[n++] = xy ? LO_UINT16(a->x) : 0;
        e[n++] = xy ? HI_UINT16(a->x) : 0;
        e[n++] = xy ? LO_UINT16(a->y) : 0;
        e[n++] = xy ? HI_UINT16(a->y) : 0;
        e[n++] = hs ? LO_UINT16(hue) : 0;
        e[n++] = hs ? HI_UINT16(hue) : 0;
        e[n++] = hs ? a->sat : 0;
        e[n++] = hs ? a->loopActive : 0;
        e[n++] = hs ? a->loopDir : 0;
        e[n++] = hs ? LO_UINT16(a->loopTime) : 0;
        e[n++] = hs ? HI_UINT16(a->loopTime) : 0;
        e[n++] = ct ? LO_UINT16(a->ct) : 0;
        e[n++] = ct ? HI_UINT16(a->ct) : 0;
    }
    s->extFieldLen = n;
}

static void scene_recall(light_ep_t *L, zcl_sceneEntry_t *s)
{
    u8 *p = s->extField;
    u8 *end = s->extField + s->extFieldLen;
    u16 tt = s->transTime * 10 + s->transTime100ms;
    s8 onOff = -1;

    while (p + 3 <= end) {
        u16 cl = BUILD_U16(p[0], p[1]);
        u8 len = p[2];
        p += 3;
        if (p + len > end) {
            break;
        }
        if (cl == ZCL_CLUSTER_GEN_ON_OFF && len >= 1) {
            onOff = p[0];
        } else if (cl == ZCL_CLUSTER_GEN_LEVEL_CONTROL && len >= 1) {
            an_moveToClamped(L, AN_LEVEL, p[0], tt);
        } else if (cl == ZCL_CLUSTER_LIGHTING_COLOR_CONTROL && len >= 13 && L->a.colorCaps) {
            u16 x = BUILD_U16(p[0], p[1]);
            u16 y = BUILD_U16(p[2], p[3]);
            u16 hue = BUILD_U16(p[4], p[5]);
            u8 sat = p[6];
            u8 loop = p[7];
            u16 ct = BUILD_U16(p[11], p[12]);
            if ((x || y) && (L->a.colorCaps & ZCL_COLOR_CAPABILITIES_BIT_X_Y_ATTRIBUTES)) {
                color_stopOthers(L, ZCL_COLOR_MODE_CURRENT_X_Y);
                color_setMode(L, ZCL_COLOR_MODE_CURRENT_X_Y, FALSE);
                an_moveToClamped(L, AN_X, x, tt);
                an_moveToClamped(L, AN_Y, y, tt);
            } else if ((hue || sat || loop) && (L->a.colorCaps & ZCL_COLOR_CAPABILITIES_BIT_HUE_SATURATION)) {
                color_stopOthers(L, ZCL_COLOR_MODE_CURRENT_HUE_SATURATION);
                color_loopStop(L);
                color_setMode(L, ZCL_COLOR_MODE_CURRENT_HUE_SATURATION, TRUE);
                hue_moveTo(L, hue, COLOR_CTRL_DIRECTION_SHORTEST_DISTANCE, tt);
                an_moveToClamped(L, AN_SAT, sat, tt);
                if (loop) {
                    zcl_colorCtrlColorLoopSetCmd_t c;
                    memset(&c, 0, sizeof(c));
                    c.updateFlags.bits.action = 1;
                    c.updateFlags.bits.direction = 1;
                    c.updateFlags.bits.time = 1;
                    c.action = COLOR_LOOP_SET_ACTION_FROM_ENHANCED_CURRENT_HUE;
                    c.direction = p[8];
                    c.time = BUILD_U16(p[9], p[10]);
                    loop_set(L, &c);
                }
            } else if (ct && (L->a.colorCaps & ZCL_COLOR_CAPABILITIES_BIT_COLOR_TEMPERATURE)) {
                color_stopOthers(L, ZCL_COLOR_MODE_COLOR_TEMPERATURE_MIREDS);
                color_setMode(L, ZCL_COLOR_MODE_COLOR_TEMPERATURE_MIREDS, FALSE);
                an_moveToClamped(L, AN_CT, ct, tt);
            }
        }
        p += len;
    }
    if (onOff >= 0) {
        light_onOffSet(L, onOff ? ZCL_CMD_ONOFF_ON : ZCL_CMD_ONOFF_OFF);
    }
    an_updateRemaining(L);
    light_changed(L);
}

status_t app_sceneCb(zclIncomingAddrInfo_t *pAddrInfo, u8 cmdId, void *cmdPayload)
{
    light_ep_t *L = ep_get(pAddrInfo->dstEp);

    if (!L || pAddrInfo->dirCluster != ZCL_FRAME_CLIENT_SERVER_DIR) {
        return ZCL_STA_SUCCESS;
    }
    switch (cmdId) {
    case ZCL_CMD_SCENE_STORE_SCENE:
        scene_store(L, (zcl_sceneEntry_t *)cmdPayload);
        break;
    case ZCL_CMD_SCENE_RECALL_SCENE:
        scene_recall(L, (zcl_sceneEntry_t *)cmdPayload);
        break;
    default:
        return ZCL_STA_UNSUP_MANU_CLUSTER_COMMAND;
    }
    return ZCL_STA_SUCCESS;
}

/* ------------------------------------------------------------------------------------------------
 * Identify
 */
static s32 identifyTimerCb(void *arg)
{
    light_ep_t *L = (light_ep_t *)arg;

    if (L->a.identifyTime == 0) {
        light_blinkStop(L);
        L->identifyTimer = NULL;
        return -1;
    }
    L->a.identifyTime--;
    return 0;
}

void app_identifyStart(u8 endpoint, u16 identifyTime)
{
    light_ep_t *L = ep_get(endpoint);
    if (!L) {
        return;
    }
    L->a.identifyTime = identifyTime;
    if (identifyTime == 0) {
        if (L->identifyTimer) {
            TL_ZB_TIMER_CANCEL(&L->identifyTimer);
        }
        light_blinkStop(L);
    } else if (!L->identifyTimer) {
        light_blink(L, identifyTime > 255 ? 255 : identifyTime, 500, 500);
        L->identifyTimer = TL_ZB_TIMER_SCHEDULE(identifyTimerCb, L, 1000);
    }
}

status_t app_identifyCb(zclIncomingAddrInfo_t *pAddrInfo, u8 cmdId, void *cmdPayload)
{
    light_ep_t *L = ep_get(pAddrInfo->dstEp);

    if (!L || pAddrInfo->dirCluster != ZCL_FRAME_CLIENT_SERVER_DIR) {
        return ZCL_STA_SUCCESS;
    }
    if (cmdId == ZCL_CMD_IDENTIFY) {
        app_identifyStart(pAddrInfo->dstEp, ((zcl_identifyCmd_t *)cmdPayload)->identifyTime);
    } else if (cmdId == ZCL_CMD_TRIGGER_EFFECT) {
        switch (((zcl_triggerEffect_t *)cmdPayload)->effectId) {
        case IDENTIFY_EFFECT_BLINK:          light_blink(L, 1, 500, 500); break;
        case IDENTIFY_EFFECT_BREATHE:        light_breathe(L, 15); break;
        case IDENTIFY_EFFECT_OKAY:           light_blink(L, 2, 250, 250); break;
        case IDENTIFY_EFFECT_CHANNEL_CHANGE: light_blink(L, 1, 500, 7500); break;
        case IDENTIFY_EFFECT_FINISH_EFFECT:  light_breatheFinish(L); break;
        case IDENTIFY_EFFECT_STOP_EFFECT:    light_breatheStop(L); light_blinkStop(L); break;
        default: break;
        }
    }
    return ZCL_STA_SUCCESS;
}

status_t app_basicCb(zclIncomingAddrInfo_t *pAddrInfo, u8 cmdId, void *cmdPayload)
{
    return ZCL_STA_UNSUP_CLUSTER_COMMAND;
}

/* ------------------------------------------------------------------------------------------------
 * Foundation commands: persist start-up attributes when written, start identify on write.
 */
void app_zclProcessIncomingMsg(zclIncoming_t *pInHdlrMsg)
{
    u8 cmd = pInHdlrMsg->hdr.cmd;

    if (cmd == ZCL_CMD_WRITE || cmd == ZCL_CMD_WRITE_NO_RSP) {
        u16 cluster = pInHdlrMsg->msg->indInfo.cluster_id;
        u8 ep = pInHdlrMsg->msg->indInfo.dst_ep;
        zclWriteCmd_t *w = (zclWriteCmd_t *)pInHdlrMsg->attrCmd;
        for (u8 i = 0; i < w->numAttr; i++) {
            u16 id = w->attrList[i].attrID;
            if (cluster == ZCL_CLUSTER_GEN_IDENTIFY && id == ZCL_ATTRID_IDENTIFY_TIME) {
                light_ep_t *L = ep_get(ep);
                if (L) {
                    app_identifyStart(ep, L->a.identifyTime);
                }
            } else if (cluster == ZCL_CLUSTER_GEN_BASIC && id == ATTRID_GL_PWM_FREQ) {
                if (g_cfg.freqIdx >= PWM_FREQ_NUM) {
                    g_cfg.freqIdx = PWM_FREQ_DEFAULT_IDX;
                }
                hw_pwmSetFreq(g_cfg.freqIdx);
                cfg_save();
            } else if (cluster == ZCL_CLUSTER_GEN_BASIC && id == ATTRID_GL_GAMMA) {
                if (g_cfg.gamma10 < GAMMA10_MIN) g_cfg.gamma10 = GAMMA10_MIN;
                if (g_cfg.gamma10 > GAMMA10_MAX) g_cfg.gamma10 = GAMMA10_MAX;
                light_gammaUpdate();
                light_renderAll();
                cfg_save();
            } else if (cluster == ZCL_CLUSTER_GEN_LEVEL_CONTROL && id == ZCL_ATTRID_LEVEL_ON_OFF_TRANSITION_TIME) {
                light_ep_t *L = ep_get(ep);
                if (L) {
                    if (L->a.onOffTransition > TRANSITION_MAX) {
                        L->a.onOffTransition = TRANSITION_MAX;
                    }
                    g_cfg.transition[L->ep - EP_FIRST] = (u8)L->a.onOffTransition;
                    cfg_save();
                }
            } else {
                g_attrsDirty = TRUE;
            }
        }
    }
}
