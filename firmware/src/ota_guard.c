/********************************************************************************************************
 * @file    ota_guard.c
 *
 * @brief   OTA with automatic rollback.
 *
 * The Telink OTA client downloads the new image into the other flash half (0x0 or 0x40000), checks
 * its CRC, marks it bootable (byte 8 = 0x4B, "KNLT") and clears the old half's mark. The boot ROM
 * boots whichever half is marked. On its own that has no way back if the new image is broken.
 *
 * This module adds a probation period:
 *   - Before the OTA switch-over, a record with the old image's address is written to GUARD_ADDR.
 *   - Every boot during probation burns one "attempt" byte in that record. The hardware watchdog
 *     (always on, fed from the main loop) turns a freeze into a reset, so a freezing or
 *     boot-looping image keeps burning attempts.
 *   - The new image confirms itself (erases the record) once it has run for CONFIRM_S seconds
 *     AND is joined to a Zigbee network. If it is not joined within GIVE_UP_S, it resets itself.
 *   - When GUARD_MAX_BOOTS attempts are used up, the old image's boot mark is restored (its first
 *     sector is rewritten with byte 8 = 0x4B), the new image's mark is cleared and the chip resets
 *     into the old image. The old image is only restored if its CRC is intact.
 *
 * Crossgrade check: when the other half holds a stock image (Gledopto 0x124F / 0x1419, version below
 * ours), we were just installed over the stock firmware. The same image type is used by other
 * Gledopto-made controllers (e.g. Candeo C-ZB-LC20v2) whose pins may differ, so we only stay if
 * that stock image sets up the same output, button and LED pins as this firmware. Otherwise we hand
 * the device straight back to it, before any output pin is touched.
 *
 * Not covered: an image so broken that it dies before ota_guard_boot() runs (very early start-up).
 *******************************************************************************************************/
#include "app.h"

#define GUARD_ADDR          0x74000         /* own 4 KB sector, outside app/OTA/NV areas */
#define GUARD_MAGIC         0x44524750      /* "PGRD" */
#define GUARD_MARK_OFS      16
#define GUARD_MAX_BOOTS     3
#define CONFIRM_S           60
#define GIVE_UP_S           300
#define WD_INTERVAL_MS      15000
#define TL_BOOT_FLAG        0x4B

typedef struct {
    u32 magic;
    u32 oldAddr;
    u32 resv[2];
    u8  marks[GUARD_MAX_BOOTS + 1];
} guard_rec_t;

/* g_mPool (Zigbee buffer pool, > 4 KB) is unused this early in start-up: borrowed as a buffer */

static u8  g_probation = 0;
static u32 g_upSec = 0;
static u32 g_secTick = 0;

static void guard_clear(void)
{
    flash_unlock();
    flash_erase(GUARD_ADDR);
    flash_lock();
}

/* Make the old image bootable again and the current one not, then reset. */
static void guard_rollback(u32 oldAddr)
{
    u32 curAddr = mcuBootAddrGet();
    u8 *buf = (u8 *)&g_mPool;
    u8 zero = 0;

    if ((oldAddr != 0 && oldAddr != FLASH_ADDR_OF_OTA_IMAGE) || oldAddr == curAddr || !ota_newImageValid(oldAddr)) {
        /* nothing sane to go back to: stay on the current image */
        guard_clear();
        return;
    }

    flash_read(oldAddr, 4096, buf);
    buf[8] = TL_BOOT_FLAG;

    flash_unlock();
    flash_erase(oldAddr);
    for (u32 i = 0; i < 4096; i += 256) {
        flash_write(oldAddr + i, 256, buf + i);
    }
    flash_write(curAddr + 8, 1, &zero);     /* current image no longer bootable */
    flash_erase(GUARD_ADDR);
    flash_lock();

    SYSTEM_RESET();
}

/* ------------------------------------------------------------------------------------------------
 * Crossgrade check: on the first boot after an update from a stock image, look inside that image
 * (still in the other flash bank) and stay only if it drives the same hardware as this firmware.
 * Read from the stock binaries (GL-C-011P 0x29013001, GL-C-002P 0x23013001 and 0x25013001):
 *  - "GLEDOPTO" manufacturer name (Candeo C-ZB-LC20v2 shares the update IDs but says "Candeo")
 *  - the PWM pin set-up: gpio_set_func(PC4, PWM2), (PC3, PWM1), (PC2, PWM0), (PD2, PWM3), (PB4, PWM4)
 *  - the key scan table { PB7, PC0 }
 *  - the indicator LED writer, whose pin order differs between versions (stored as g_cfg.ledMap)
 */
u8 g_detectedLedMap = LED_MAP_NONE;

#define SCAN_CHUNK      4096
#define SCAN_OVERLAP    64

static const u8 g_sigName[]  = { 'G','L','E','D','O','P','T','O' };
static const u8 g_sigKeys[]  = { 0x80,0x01,0x00,0x00, 0x01,0x02,0x00,0x00 };
static const u8 g_sigPwm[5][6] = {
    { 0x84,0xa0, 0x80,0xf0, 0x16,0xa1 },    /* r0 = 0x84 << 2 = PC4, r1 = AS_PWM2 */
    { 0x82,0xa0, 0x80,0xf0, 0x15,0xa1 },    /* PC3, AS_PWM1 */
    { 0x81,0xa0, 0x80,0xf0, 0x14,0xa1 },    /* PC2, AS_PWM0 */
    { 0xc1,0xa0, 0x80,0xf0, 0x17,0xa1 },    /* PD2, AS_PWM3 */
    { 0x88,0xa0, 0x40,0xf0, 0x18,0xa1 },    /* PB4, AS_PWM4 */
};
static const u8 g_sigLed[] = { 0x30,0x65, 0x00,0xf6, 0x03,0xfe, 0x0d,0xf6, 0x2d,0xfe, 0x14,0xf6, 0x24,0xfe };

static bool sig_at(const u8 *p, const u8 *sig, u32 len)
{
    for (u32 i = 0; i < len; i++) {
        if (p[i] != sig[i]) {
            return FALSE;
        }
    }
    return TRUE;
}

/* LED writer body: three times { pin load, mov r1,<argN>, bl gpio_write }. Returns the ledMap
 * (2-bit index into {PB1, PA0, PA1} per argument R, G, B) or LED_MAP_NONE. */
static u8 led_parse(const u8 *p)
{
    u8 map = 0, seen = 0;

    for (u32 n = 0; n < 3; n++) {
        if (p[1] != 0xa0) {
            return LED_MAP_NONE;
        }
        u32 pin = p[0];
        p += 2;
        if (p[1] == 0xf0 && (p[0] & 0x3f) == 0x00) {   /* lsl r0, r0, #k (k in bits 6..10) */
            pin <<= ((p[0] >> 6) | ((p[1] & 0x7) << 2));
            p += 2;
        }
        u8 arg;
        if (p[1] != 0xec) {
            return LED_MAP_NONE;
        }
        switch (p[0]) {
        case 0x19: arg = 0; break;      /* first argument (red) */
        case 0x29: arg = 1; break;      /* green */
        case 0x21: arg = 2; break;      /* blue */
        default:   return LED_MAP_NONE;
        }
        p += 2 + 4;                     /* mov + bl */
        u8 idx;
        switch (pin) {
        case 0x102: idx = 0; break;     /* PB1 */
        case 0x001: idx = 1; break;     /* PA0 */
        case 0x002: idx = 2; break;     /* PA1 */
        default:    return LED_MAP_NONE;
        }
        if (seen & (1 << arg)) {
            return LED_MAP_NONE;
        }
        seen |= 1 << arg;
        map |= idx << (arg * 2);
    }
    return seen == 7 ? map : LED_MAP_NONE;
}

static bool guard_hardwareMatches(u32 addr, u32 size)
{
    u8 *buf = (u8 *)&g_mPool;
    u32 pwmPos[5] = { 0 };
    u8  found = 0;          /* bit 0 name, bit 1 keys, bits 2..6 pwm */
    u8  ledMap = LED_MAP_NONE;

    for (u32 ofs = 0; ofs < size; ofs += SCAN_CHUNK - SCAN_OVERLAP) {
        u32 len = size - ofs < SCAN_CHUNK ? size - ofs : SCAN_CHUNK;
        flash_read(addr + ofs, len, buf);
        drv_wd_clear();
        for (u32 i = 0; i + SCAN_OVERLAP <= len; i++) {   /* the overlap covers the rest */
            const u8 *p = buf + i;
            if (p[0] == 'G' && sig_at(p, g_sigName, sizeof(g_sigName))) {
                found |= 1;
            }
            if ((i & 3) == 0 && p[0] == 0x80 && sig_at(p, g_sigKeys, sizeof(g_sigKeys))) {
                found |= 2;
            }
            if ((i & 1) == 0) {
                for (u32 k = 0; k < 5; k++) {
                    if (p[0] == g_sigPwm[k][0] && sig_at(p, g_sigPwm[k], 6)) {
                        found |= 4 << k;
                        pwmPos[k] = ofs + i;
                    }
                }
                if (p[0] == 0x30 && ledMap == LED_MAP_NONE && sig_at(p, g_sigLed, sizeof(g_sigLed))) {
                    ledMap = led_parse(p + sizeof(g_sigLed));
                }
            }
        }
        if (len < SCAN_CHUNK) {
            break;
        }
    }
    if (found != 0x7F || ledMap == LED_MAP_NONE) {
        return FALSE;
    }
    /* the five gpio_set_func calls must be one block (0x48 bytes in all known images) */
    u32 lo = pwmPos[0], hi = pwmPos[0];
    for (u32 k = 1; k < 5; k++) {
        if (pwmPos[k] < lo) lo = pwmPos[k];
        if (pwmPos[k] > hi) hi = pwmPos[k];
    }
    if (hi - lo > 0x80) {
        return FALSE;
    }
    g_detectedLedMap = ledMap;
    return TRUE;
}

static void guard_crossgradeCheck(void)
{
    u32 curAddr = mcuBootAddrGet();
    u32 oldAddr = curAddr ? 0 : FLASH_ADDR_OF_OTA_IMAGE;
    u8 hdr[0x1C];

    flash_read(oldAddr, sizeof(hdr), hdr);
    u32 ver   = hdr[2] | (hdr[3] << 8) | (hdr[4] << 16) | ((u32)hdr[5] << 24);
    u16 manuf = hdr[0x12] | (hdr[0x13] << 8);
    u16 type  = hdr[0x14] | (hdr[0x15] << 8);
    u32 size  = hdr[0x18] | (hdr[0x19] << 8) | (hdr[0x1A] << 16) | ((u32)hdr[0x1B] << 24);

    if (hdr[9] != 'N' || hdr[10] != 'L' || hdr[11] != 'T' ||
        manuf != MANUFACTURER_CODE_TELINK || type != IMAGE_TYPE || (ver >> 24) >= APP_RELEASE ||
        size < 0x1000 || size > FLASH_ADDR_OF_OTA_IMAGE) {
        return;                             /* not a stock image of this family: nothing to check */
    }
    if (!guard_hardwareMatches(oldAddr, size)) {
        guard_rollback(oldAddr);            /* other hardware: back to its own firmware */
    }
}

/* Call once, early in main() right after drv_platform_init(). */
void ota_guard_boot(void)
{
    guard_rec_t rec;

    drv_wd_setInterval(WD_INTERVAL_MS);
    drv_wd_start();

    guard_crossgradeCheck();

    flash_read(GUARD_ADDR, sizeof(rec), (u8 *)&rec);
    if (rec.magic != GUARD_MAGIC) {
        return;
    }

    u8 used = 0;
    while (used < GUARD_MAX_BOOTS && rec.marks[used] == 0) {
        used++;
    }
    if (used >= GUARD_MAX_BOOTS) {
        guard_rollback(rec.oldAddr);
        return;                             /* only reached if there was nothing to roll back to */
    }

    u8 zero = 0;
    flash_unlock();
    flash_write(GUARD_ADDR + GUARD_MARK_OFS + used, 1, &zero);
    flash_lock();
    g_probation = 1;
    g_secTick = clock_time();
}

/* Call every main-loop pass. Feeds the watchdog and handles confirmation. */
void ota_guard_loop(void)
{
    drv_wd_clear();

    if (!g_probation) {
        return;
    }
    if (clock_time_exceed(g_secTick, 1000 * 1000)) {
        g_secTick += CLOCK_16M_SYS_TIMER_CLK_1S;
        g_upSec++;

        if (g_upSec >= CONFIRM_S && zb_isDeviceJoinedNwk()) {
            guard_clear();
            g_probation = 0;
        } else if (g_upSec >= GIVE_UP_S) {
            SYSTEM_RESET();                 /* counts as a failed boot */
        }
    }
}

/* Call right before ota_mcuReboot(). */
void ota_guard_arm(void)
{
    guard_rec_t rec;
    memset(&rec, 0xff, sizeof(rec));
    rec.magic = GUARD_MAGIC;
    rec.oldAddr = mcuBootAddrGet();

    flash_unlock();
    flash_erase(GUARD_ADDR);
    flash_write(GUARD_ADDR, sizeof(rec), (u8 *)&rec);
    flash_lock();
}

/* Call if ota_mcuReboot() returned (new image rejected). */
void ota_guard_disarm(void)
{
    guard_clear();
}
