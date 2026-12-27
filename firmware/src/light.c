/********************************************************************************************************
 * @file    light.c
 *
 * @brief   PWM outputs and colour rendering for the GL-C-011P custom firmware.
 *
 * Output values are linear (duty cycle = value), no gamma curve: level 254 = 100 % duty,
 * level 1 = 0.4 %. Colour mixing works on 16-bit values.
 *******************************************************************************************************/
#include "app.h"

/* PWM clock 24 MHz: 600 Hz = 40000 ticks .. 8000 Hz = 3000 ticks (fits the 16-bit counter). */
#define PWM_CLK_HZ          24000000

#define BREATHE_STEP_MS     20
#define BREATHE_STEPS       50      /* 50 x 20 ms = 1 s per breath */

/* Frequency table. The stock Reset-button cycle is 1000 -> 2000 -> 4000 -> 8000 -> 600 -> 800 Hz,
 * and the pink flash count is the table position (600 Hz = 1 flash .. 8000 Hz = 6 flashes). */
const u16 g_pwmFreqTab[PWM_FREQ_NUM] = { 600, 800, 1000, 2000, 4000, 8000 };

enum { CH_R, CH_G, CH_B, CH_C, CH_W, CH_NUM };

typedef struct {
    u32 pin;
    u8 pwm;
    u8 func;
} pwm_ch_t;

static const pwm_ch_t g_ch[CH_NUM] = {
    { OUT_R_PIN, OUT_R_PWM, OUT_R_FUNC },
    { OUT_G_PIN, OUT_G_PWM, OUT_G_FUNC },
    { OUT_B_PIN, OUT_B_PWM, OUT_B_FUNC },
    { OUT_C_PIN, OUT_C_PWM, OUT_C_FUNC },
    { OUT_W_PIN, OUT_W_PWM, OUT_W_FUNC },
};

static u16 g_pwmPeriod = PWM_CLK_HZ / 1000;
static u16 g_chVal[CH_NUM];

static void hw_chWrite(u8 ch, u16 val)
{
    u32 cmp;

    g_chVal[ch] = val;
    if (val == 0xFFFF) {
        cmp = g_pwmPeriod;
    } else {
        cmp = ((u32)val * g_pwmPeriod) >> 16;
    }
    pwm_set_cycle_and_duty(g_ch[ch].pwm, g_pwmPeriod, (u16)cmp);
}

void hw_pwmSetFreq(u8 idx)
{
    if (idx >= PWM_FREQ_NUM) {
        idx = PWM_FREQ_DEFAULT_IDX;
    }
    g_pwmPeriod = PWM_CLK_HZ / g_pwmFreqTab[idx];
    for (u8 i = 0; i < CH_NUM; i++) {
        hw_chWrite(i, g_chVal[i]);
    }
}

void hw_pwmInit(void)
{
    pwm_set_clk(CLOCK_SYS_CLOCK_HZ, PWM_CLK_HZ);
    g_pwmPeriod = PWM_CLK_HZ / g_pwmFreqTab[g_cfg.freqIdx < PWM_FREQ_NUM ? g_cfg.freqIdx : PWM_FREQ_DEFAULT_IDX];
    for (u8 i = 0; i < CH_NUM; i++) {
        g_chVal[i] = 0;
        pwm_set_mode(g_ch[i].pwm, PWM_NORMAL_MODE);
        pwm_set_phase(g_ch[i].pwm, 0);
        pwm_set_cycle_and_duty(g_ch[i].pwm, g_pwmPeriod, 0);
        gpio_set_func(g_ch[i].pin, g_ch[i].func);
        pwm_start(g_ch[i].pwm);
    }
}

/* ------------------------------------------------------------------------------------------------
 * Colour maths
 */
/* Brightness curve: level 0..254 -> 16-bit output, out = (level/254)^gamma. Gamma only shapes the
 * brightness, not the colour mix. Fixed-point maths (no float/libm on this toolchain). */
/* Kept at every second level (128 entries, interpolated in lvlQ8) to save RAM for five lights. */
#define GAMMA_TAB_NUM   (ZCL_LEVEL_ATTR_MAX_LEVEL / 2 + 1)     /* levels 0, 2, .. 254 */
static u16 g_gammaTab[GAMMA_TAB_NUM];

/* log2(x / 65536) in Q16, for 0 < x <= 65536 (result <= 0) */
static s32 log2_q16(u32 x)
{
    s32 r = 0;
    while (x < 0x10000) {
        x <<= 1;
        r -= 0x10000;
    }
    for (s32 b = 0x8000; b; b >>= 1) {     /* x in [1, 2) Q16: square and take bits */
        x = ((x >> 1) * (x >> 1)) >> 14;   /* x*x >> 16 without 64-bit maths */
        if (x >= 0x20000) {
            x >>= 1;
            r += b;
        }
    }
    return r;
}

/* 2^(y / 65536) in Q16, for y <= 0 */
static u32 exp2_q16(s32 y)
{
    s32 n = y >> 16;                        /* floor */
    u32 f = (u32)(y - (n << 16));           /* 0 .. 65535 */
    u32 p = 629;                            /* 2^f ~ 1 + f(0.6931 + f(0.2402 + f(0.0555 + f*0.0096))) */
    p = 3638 + ((p * f) >> 16);
    p = 15743 + ((p * f) >> 16);
    p = 45426 + ((p * f) >> 16);
    p = 0x10000 + ((p * f) >> 16);
    if (n <= -31) {
        return 0;
    }
    return p >> (-n);
}

void light_gammaUpdate(void)
{
    u8 g = g_cfg.gamma10;
    if (g < GAMMA10_MIN || g > GAMMA10_MAX) {
        g = GAMMA10_DEFAULT;
    }
    g_gammaTab[0] = 0;
    for (u32 i = 2; i <= ZCL_LEVEL_ATTR_MAX_LEVEL; i += 2) {
        u32 lin = (i * 0xFFFF) / ZCL_LEVEL_ATTR_MAX_LEVEL;
        u32 v;
        if (g == 10 || i == ZCL_LEVEL_ATTR_MAX_LEVEL) {
            v = lin;
        } else {
            s32 l = log2_q16((i << 16) / ZCL_LEVEL_ATTR_MAX_LEVEL);
            v = exp2_q16((l * g) / 10);
            if (v > 0xFFFF) v = 0xFFFF;
            if (v < 24) v = 24;             /* keep the lowest levels visible (>= 1 PWM tick at 8 kHz) */
        }
        g_gammaTab[i / 2] = (u16)v;
    }
}

/* Gamma-corrected output for a level with 8 fractional bits (0 .. 254 << 8), interpolated. */
static u16 lvlQ8(u32 l8)
{
    u32 i = l8 >> 9;                    /* table step = 2 levels = 512 in Q8 */
    if (i >= GAMMA_TAB_NUM - 1) {
        return g_gammaTab[GAMMA_TAB_NUM - 1];
    }
    u32 a = g_gammaTab[i], b = g_gammaTab[i + 1];
    return (u16)(a + (((b - a) * (l8 & 0x1FF)) >> 9));
}

/* Smootherstep easing 6x^5 - 15x^4 + 10x^3 (as ESPHome's light transitions), Q12 in and out. */
u32 ease_q12(u32 q)
{
    if (q >= 4096) {
        return 4096;
    }
    s32 x = (s32)q;
    s32 x3 = (((x * x) >> 12) * x) >> 12;
    s32 inner = ((x * (6 * x - 15 * 4096)) >> 12) + 10 * 4096;
    return (u32)((x3 * inner) >> 12);
}

/* Current brightness, pre-gamma, x256: follows a running level transition at full resolution. */
static u32 levelQ8(const light_ep_t *L)
{
    s32 v = (L->anNum && L->an[AN_LEVEL].remain) ? L->an[AN_LEVEL].cur : ((s32)L->a.curLevel << 8);
    if (v < 0) v = 0;
    if (v > (ZCL_LEVEL_ATTR_MAX_LEVEL << 8)) v = ZCL_LEVEL_ATTR_MAX_LEVEL << 8;
    return (u32)v;
}

static inline u16 scale16(u16 a, u16 b)
{
    return (u16)(((u32)a * b + 0x8000) / 0xFFFF);
}

/* Tunable white: share 'lvl' between cool and warm by colour temperature (sum = lvl). */
static void ctMix(const ep_attrs_t *a, u16 lvl, u16 *cool, u16 *warm)
{
    u32 span = a->ctMax - a->ctMin;
    u32 pos = (a->ct < a->ctMin) ? 0 : (a->ct > a->ctMax) ? span : (u32)(a->ct - a->ctMin);
    u32 w = span ? ((u32)lvl * pos) / span : lvl / 2;

    *warm = (u16)w;
    *cool = lvl - (u16)w;
}

/* HSV to RGB: h = 0..65535 (full circle), s and v = 0..65535. */
static void hsvToRgb(u16 h, u16 s, u16 v, u16 *rgb)
{
    if (s == 0) {
        rgb[0] = rgb[1] = rgb[2] = v;
        return;
    }
    u32 hh = (u32)h * 6;
    u8 region = (u8)(hh >> 16);
    u16 f = (u16)(hh & 0xFFFF);
    u16 p = scale16(v, 0xFFFF - s);
    u16 q = scale16(v, 0xFFFF - scale16(s, f));
    u16 t = scale16(v, 0xFFFF - scale16(s, 0xFFFF - f));

    switch (region) {
    case 0:  rgb[0] = v; rgb[1] = t; rgb[2] = p; break;
    case 1:  rgb[0] = q; rgb[1] = v; rgb[2] = p; break;
    case 2:  rgb[0] = p; rgb[1] = v; rgb[2] = t; break;
    case 3:  rgb[0] = p; rgb[1] = q; rgb[2] = v; break;
    case 4:  rgb[0] = t; rgb[1] = p; rgb[2] = v; break;
    default: rgb[0] = v; rgb[1] = p; rgb[2] = q; break;
    }
}

/* CIE xy to linear RGB (sRGB primaries), normalised so the strongest channel = v. */
static void xyToRgb(u16 cx, u16 cy, u16 v, u16 *rgb)
{
    float x = (float)cx / 65536.0f;
    float y = (float)cy / 65536.0f;
    if (y < 0.001f) {
        y = 0.001f;
    }
    float X = x / y;
    float Z = (1.0f - x - y) / y;
    float c[3];
    c[0] =  3.2406f * X - 1.5372f - 0.4986f * Z;
    c[1] = -0.9689f * X + 1.8758f + 0.0415f * Z;
    c[2] =  0.0557f * X - 0.2040f + 1.0570f * Z;

    float m = 0.0f;
    for (u8 i = 0; i < 3; i++) {
        if (c[i] < 0.0f) {
            c[i] = 0.0f;
        }
        if (c[i] > m) {
            m = c[i];
        }
    }
    for (u8 i = 0; i < 3; i++) {
        rgb[i] = (m > 0.0f) ? (u16)((c[i] / m) * (float)v) : 0;
    }
}

static void colorRgb(const ep_attrs_t *a, u16 lvl, u16 *rgb)
{
    if (a->colorMode == ZCL_COLOR_MODE_CURRENT_X_Y) {
        xyToRgb(a->x, a->y, lvl, rgb);
    } else {
        u16 s = (a->sat >= ZCL_COLOR_ATTR_SATURATION_MAX) ? 0xFFFF :
                (u16)(((u32)a->sat * 0xFFFF) / ZCL_COLOR_ATTR_SATURATION_MAX);
        hsvToRgb(a->enhHue, s, lvl, rgb);
    }
}

/* ------------------------------------------------------------------------------------------------
 * Render one endpoint to its channels
 */
void light_render(light_ep_t *L)
{
    const ep_attrs_t *a = &L->a;
    bool on = a->onOff;
    if (!L->fadeTimer) {        /* no on/off fade running: follow the attribute */
        L->fade = a->onOff ? FADE_ONE : 0;
    }
    /* All dimming happens before the gamma curve, so fades look even (as in ESPHome). */
    u32 l8 = levelQ8(L);
    u32 lvlPre = (l8 * (L->fade >> 4)) >> 12;              /* on/off fade */
    if (L->blinkDark) {         /* identify blinking inverts the current state */
        on = !on;
        lvlPre = on ? l8 : 0;
    }
    if (L->breatheActive) {     /* breathe: fade from the current level (full if off) to dark and back */
        u32 base = a->onOff ? l8 : ((u32)ZCL_LEVEL_ATTR_MAX_LEVEL << 8);
        u32 half = BREATHE_STEPS / 2;
        u32 st = L->breatheStep;
        u32 k = (st < half) ? (half - st) : (st - half);    /* half..0..half */
        lvlPre = (base * ease_q12((k << 12) / half)) >> 12;
    }
    u16 lvl = lvlQ8(lvlPre);
    u16 rgb[3] = { 0, 0, 0 };
    u16 cool = 0, warm = 0;
    u8 idx = L->ep - EP_FIRST;

    switch (g_cfg.mode) {
    case MODE_2CCT:
        ctMix(a, lvl, &cool, &warm);
        if (idx == 0) {         /* lower strip: R = warm, G = cool */
            hw_chWrite(CH_R, warm);
            hw_chWrite(CH_G, cool);
            hw_chWrite(CH_B, 0);
        } else {                /* upper strip: C = cool, W = warm */
            hw_chWrite(CH_C, cool);
            hw_chWrite(CH_W, warm);
        }
        return;

    case MODE_DIMMER:           /* five lights: endpoint 11..15 = R, G, B, C, W */
        if (idx < CH_NUM) {
            hw_chWrite(idx, lvl);
        }
        return;

    case MODE_CCT:
        ctMix(a, lvl, &cool, &warm);
        break;

    case MODE_RGB:
        colorRgb(a, lvl, rgb);
        break;

    case MODE_RGBW:
        if (a->colorMode == ZCL_COLOR_MODE_COLOR_TEMPERATURE_MIREDS) {
            warm = lvl;         /* white channel only */
        } else {
            colorRgb(a, lvl, rgb);
        }
        break;

    case MODE_RGBCCT:           /* two lights, both can be on: ep 11 = colour on R,G,B, ep 12 = white on C,W */
        if (idx == 0) {
            colorRgb(a, lvl, rgb);
            hw_chWrite(CH_R, rgb[0]);
            hw_chWrite(CH_G, rgb[1]);
            hw_chWrite(CH_B, rgb[2]);
        } else {
            ctMix(a, lvl, &cool, &warm);
            hw_chWrite(CH_C, cool);
            hw_chWrite(CH_W, warm);
        }
        return;

    default:
        break;
    }

    hw_chWrite(CH_R, rgb[0]);
    hw_chWrite(CH_G, rgb[1]);
    hw_chWrite(CH_B, rgb[2]);
    hw_chWrite(CH_C, cool);
    hw_chWrite(CH_W, warm);
}

void light_renderAll(void)
{
    if (g_numEps < 2) {
        /* single-endpoint modes: make sure unused channels are off */
        for (u8 i = 0; i < CH_NUM; i++) {
            hw_chWrite(i, 0);
        }
    }
    for (u8 i = 0; i < g_numEps; i++) {
        light_render(&g_eps[i]);
    }
}

/* ------------------------------------------------------------------------------------------------
 * On/off fade (default transition)
 */
#define FADE_STEP_MS        20

static s32 light_fadeTimerCb(void *arg)
{
    light_ep_t *L = (light_ep_t *)arg;
    bool done = FALSE;

    /* eased from the factor at the start to the target over the full length (as ESPHome) */
    L->fadeElapsed++;
    if (L->fadeElapsed >= L->fadeTotal) {
        L->fade = L->fadeTarget;
        done = TRUE;
    } else {
        s32 e = (s32)ease_q12(((u32)L->fadeElapsed << 12) / L->fadeTotal);
        s32 d = (s32)L->fadeTarget - (s32)L->fadeFrom;
        L->fade = (u32)((s32)L->fadeFrom + ((d * e) >> 12));
    }
    if (done) {
        L->fadeTimer = NULL;
    }
    light_render(L);
    return done ? -1 : FADE_STEP_MS;
}

/* Fade the output towards on or off over 'time' tenths of a second (attribute already set). */
void light_fadeTo(light_ep_t *L, bool on, u16 time)
{
    if (L->fadeTimer) {
        TL_ZB_TIMER_CANCEL(&L->fadeTimer);
    }
    if (time == 0 || time == 0xFFFF) {
        light_render(L);
        return;
    }
    u32 steps = ((u32)time * 100) / FADE_STEP_MS;
    if (!steps) steps = 1;
    if (steps > 0xFFFF) steps = 0xFFFF;
    L->fadeFrom = L->fade;          /* a reversed fade starts where it is and takes the full time again */
    L->fadeTarget = on ? FADE_ONE : 0;
    L->fadeTotal = (u16)steps;
    L->fadeElapsed = 0;
    L->fadeTimer = TL_ZB_TIMER_SCHEDULE(light_fadeTimerCb, L, FADE_STEP_MS);
}

/* ------------------------------------------------------------------------------------------------
 * Breathe effect: smooth fade down and up, 1 s per cycle
 */
static s32 light_breatheTimerCb(void *arg)
{
    light_ep_t *L = (light_ep_t *)arg;

    L->breatheStep++;
    if (L->breatheStep >= BREATHE_STEPS) {
        L->breatheStep = 0;
        if (L->breatheLeft) {
            L->breatheLeft--;
        }
        if (!L->breatheLeft || L->breatheFinish) {
            L->breatheTimer = NULL;
            L->breatheActive = FALSE;
            L->breatheFinish = FALSE;
            light_render(L);
            return -1;
        }
    }
    light_render(L);
    return BREATHE_STEP_MS;
}

void light_breathe(light_ep_t *L, u8 cycles)
{
    light_breatheStop(L);
    light_blinkStop(L);
    L->breatheLeft = cycles;
    L->breatheStep = 0;
    L->breatheFinish = FALSE;
    L->breatheActive = TRUE;
    light_render(L);
    L->breatheTimer = TL_ZB_TIMER_SCHEDULE(light_breatheTimerCb, L, BREATHE_STEP_MS);
}

void light_breatheFinish(light_ep_t *L)
{
    if (L->breatheActive) {
        L->breatheFinish = TRUE;
    }
}

void light_breatheStop(light_ep_t *L)
{
    if (L->breatheTimer) {
        TL_ZB_TIMER_CANCEL(&L->breatheTimer);
    }
    L->breatheActive = FALSE;
    L->breatheFinish = FALSE;
    light_render(L);
}

/* ------------------------------------------------------------------------------------------------
 * Blinking the light itself (identify, join confirmation)
 */
static s32 light_blinkTimerCb(void *arg)
{
    light_ep_t *L = (light_ep_t *)arg;

    L->blinkDark = !L->blinkDark;
    light_render(L);
    if (L->blinkDark) {
        return L->blinkOn;
    }
    if (L->blinkLeft) {
        L->blinkLeft--;
    }
    if (!L->blinkLeft) {
        L->blinkTimer = NULL;
        return -1;
    }
    return L->blinkOff;
}

/* Blink 'times' times: the light is inverted for onMs, then back to normal for offMs. */
void light_blink(light_ep_t *L, u8 times, u16 onMs, u16 offMs)
{
    light_blinkStop(L);
    light_breatheStop(L);      /* a new effect replaces the running one */
    L->blinkLeft = times;
    L->blinkOn = onMs;
    L->blinkOff = offMs;
    L->blinkTimer = TL_ZB_TIMER_SCHEDULE(light_blinkTimerCb, L, 1);
}

void light_blinkStop(light_ep_t *L)
{
    if (L->blinkTimer) {
        TL_ZB_TIMER_CANCEL(&L->blinkTimer);
    }
    L->blinkLeft = 0;
    L->blinkDark = FALSE;
    light_render(L);
}
