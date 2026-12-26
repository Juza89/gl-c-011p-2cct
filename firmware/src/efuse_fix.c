/********************************************************************************************************
 * @file    efuse_fix.c
 *
 * @brief   Replacement for the driver library's efuse_sys_check() (linked with --wrap).
 *
 *          The SDK 3.7 driver calls efuse_sys_check() from cpu_wakeup_init(). On this controller's
 *          chip it stops the CPU for good (the library version halts when the efuse chip-version
 *          field is above 9), so the firmware never got past start-up while the older stock
 *          firmware, which has no such check, runs fine. This version keeps the bookkeeping the
 *          rest of the driver uses and drops the halt.
 *******************************************************************************************************/
#include "tl_common.h"

extern unsigned char pm_bit_info_0;
extern unsigned char pm_bit_info_1;
extern unsigned int pm_get_info0(void);

u32 g_efuseInfo0 = 0;   /* kept for diagnostics */
u32 g_efuseInfo1 = 0;

void __wrap_efuse_sys_check(unsigned int info1)
{
    g_efuseInfo0 = pm_get_info0();
    g_efuseInfo1 = info1;
    pm_bit_info_1 = (info1 >> 24) & 0x03;
    pm_bit_info_0 = (info1 >> 29) & 0x07;
}

/* flash_vdd_f_calib() (called from cpu_wakeup_init) trims the flash supply from efuse/flash
 * calibration data. On this controller it hangs start-up; the older SDK the stock firmware
 * was built with doesn't have it, so it is skipped here. */
void __wrap_flash_vdd_f_calib(void)
{
}
