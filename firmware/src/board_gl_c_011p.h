/********************************************************************************************************
 * @file    board_gl_c_011p.h
 *
 * @brief   Gledopto GL-C-011P (GLED-AIR-FIVE-Controller-V1.0 + PCB-TierModule-V7.0, TLSR8258F512ET32)
 *
 * The pin assignments below match the stock firmware and were confirmed on one controller.
 *  - PD3/PD4/PD7/PB5 (out) and PC1/PB6 (in) are a bit-banged SPI to the 2.4 GHz RF
 *    remote receiver chip (dropped in this firmware, pins left idle).
 *******************************************************************************************************/
#pragma once

#if defined(__cplusplus)
extern "C" {
#endif

/* ---------------------------------------------------------------------------------------------
 * LED strip outputs: MOSFET gates (47k gate resistors), active high, common anode strip.
 * QFN-32 pin numbers in brackets.
 */
#define OUT_R_PIN               GPIO_PC4    /* [24] PWM2 */
#define OUT_R_PWM               PWM2_ID
#define OUT_R_FUNC              AS_PWM2

#define OUT_G_PIN               GPIO_PC3    /* [23] PWM1 */
#define OUT_G_PWM               PWM1_ID
#define OUT_G_FUNC              AS_PWM1

#define OUT_B_PIN               GPIO_PC2    /* [22] PWM0 */
#define OUT_B_PWM               PWM0_ID
#define OUT_B_FUNC              AS_PWM0

#define OUT_C_PIN               GPIO_PD2    /* [31] PWM3 */
#define OUT_C_PWM               PWM3_ID
#define OUT_C_FUNC              AS_PWM3

#define OUT_W_PIN               GPIO_PB4    /* [14] PWM4  */
#define OUT_W_PWM               PWM4_ID
#define OUT_W_FUNC              AS_PWM4

/* Keep the gates low until the PWM is configured. */
#define PULL_WAKEUP_SRC_PC4     PM_PIN_PULLDOWN_100K
#define PULL_WAKEUP_SRC_PC3     PM_PIN_PULLDOWN_100K
#define PULL_WAKEUP_SRC_PC2     PM_PIN_PULLDOWN_100K
#define PULL_WAKEUP_SRC_PD2     PM_PIN_PULLDOWN_100K
#define PULL_WAKEUP_SRC_PB4     PM_PIN_PULLDOWN_100K

/* ---------------------------------------------------------------------------------------------
 * Buttons: active low. BTN1 is OPT, BTN2 is Reset.
 */
#define BTN1_PIN                GPIO_PB7    /* [17] OPT */
#define BTN2_PIN                GPIO_PC0    /* [20] Reset */

#ifndef BTN_SWAP
#define BTN_OPT_PIN             BTN1_PIN
#define BTN_RST_PIN             BTN2_PIN
#else
#define BTN_OPT_PIN             BTN2_PIN
#define BTN_RST_PIN             BTN1_PIN
#endif

#define PB7_FUNC                AS_GPIO
#define PB7_OUTPUT_ENABLE       0
#define PB7_INPUT_ENABLE        1
#define PULL_WAKEUP_SRC_PB7     PM_PIN_PULLUP_10K

#define PC0_FUNC                AS_GPIO
#define PC0_OUTPUT_ENABLE       0
#define PC0_INPUT_ENABLE        1
#define PULL_WAKEUP_SRC_PC0     PM_PIN_PULLUP_10K

/* ---------------------------------------------------------------------------------------------
 * Indicator RGB LED, active low (stock colour table: 0=white, 1=yellow, 2=blue, 3=green, 4=red,
 * 16=off, 17=pink, 18=light blue).
 */
#define LED_R_PIN               GPIO_PB1    /* [6] */
#define LED_G_PIN               GPIO_PA0    /* [3] */
#define LED_B_PIN               GPIO_PA1    /* [4] */
#define LED_ACTIVE_LOW          1

#define PB1_FUNC                AS_GPIO
#define PB1_OUTPUT_ENABLE       1
#define PB1_INPUT_ENABLE        0
#define PB1_DATA_OUT            1

#define PA0_FUNC                AS_GPIO
#define PA0_OUTPUT_ENABLE       1
#define PA0_INPUT_ENABLE        0
#define PA0_DATA_OUT            1

#define PA1_FUNC                AS_GPIO
#define PA1_OUTPUT_ENABLE       1
#define PA1_INPUT_ENABLE        0
#define PA1_DATA_OUT            1

/* ---------------------------------------------------------------------------------------------
 * RF remote receiver chip (unused). Hold its chip select (PD4) high so it stays idle.
 */
#define PULL_WAKEUP_SRC_PD4     PM_PIN_PULLUP_10K

/* ADC (not used, required by the SDK voltage detect code when enabled) */
#define VOLTAGE_DETECT_ADC_PIN  GPIO_PC5

/* The SDK keyboard driver is not used, but some SDK files expect these. */
#define KB_DRIVE_PINS           {0}
#define KB_SCAN_PINS            {BTN1_PIN, BTN2_PIN}
#define KB_MAP_NORMAL           {{0x01,}, {0x02,},}
#define KB_MAP_NUM              KB_MAP_NORMAL
#define KB_MAP_FN               KB_MAP_NORMAL

#if defined(__cplusplus)
}
#endif
