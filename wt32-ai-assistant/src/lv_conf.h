/**
 * @file lv_conf.h
 * @brief LVGL 8 configuration for WT32-SC01 (480x320, ESP32-WROVER-B with PSRAM)
 */

#ifndef LV_CONF_H
#define LV_CONF_H

#include <stdint.h>

/*==================== MEMORY ====================*/
#define LV_MEM_CUSTOM 1
#define LV_MEM_CUSTOM_INCLUDE <stdlib.h>
#define LV_MEM_CUSTOM_ALLOC   ps_malloc
#define LV_MEM_CUSTOM_FREE    free

/*==================== DISPLAY ====================*/
#define LV_HOR_RES_MAX          480
#define LV_VER_RES_MAX          320
#define LV_COLOR_DEPTH          16
#define LV_COLOR_16_SWAP        1
#define LV_COLOR_SCREEN_TRANSP  0

/*==================== FONT ====================*/
#define LV_FONT_MONTSERRAT_12   1
#define LV_FONT_MONTSERRAT_14   1
#define LV_FONT_MONTSERRAT_16   1
#define LV_FONT_DEFAULT         &lv_font_montserrat_14
#define LV_FONT_FMT_TXT_LARGE   0
#define LV_USE_FONT_COMPRESSED   0
#define LV_USE_FONT_SUBPX       0
#define LV_USE_BIDI             0
#define LV_USE_ARABIC_PERSIAN_CHARS 0

/*==================== WIDGETS ====================*/
#define LV_USE_ARC          1
#define LV_USE_BAR          1
#define LV_USE_BTN          1
#define LV_USE_BTNMATRIX    0
#define LV_USE_CANVAS       1
#define LV_USE_CHECKBOX     0
#define LV_USE_DROPDOWN     0
#define LV_USE_IMG          1
#define LV_USE_LABEL        1
#define LV_USE_LINE         1
#define LV_USE_ROLLER       0
#define LV_USE_SLIDER       1
#define LV_USE_SWITCH       0
#define LV_USE_TEXTAREA     1
#define LV_USE_TABLE        0

/*==================== EXTRA WIDGETS ====================*/
#define LV_USE_CHART        0
#define LV_USE_TABVIEW      0
#define LV_USE_WIN          0
#define LV_USE_CALENDAR     0
#define LV_USE_COLORWHEEL   0
#define LV_USE_IMGBTN       0
#define LV_USE_KEYBOARD     0
#define LV_USE_LED          0
#define LV_USE_LIST         0
#define LV_USE_METER        0
#define LV_USE_MSGBOX       0
#define LV_USE_SPAN         0
#define LV_USE_SPINBOX      0
#define LV_USE_SPINNER      0
#define LV_USE_TILEVIEW     0
#define LV_USE_MENU         0
#define LV_USE_GIF          1

/*==================== THEME ====================*/
#define LV_USE_THEME_DEFAULT    1
#define LV_THEME_DEFAULT_DARK   1
#define LV_THEME_DEFAULT_GROW   1
#define LV_USE_THEME_BASIC      1

/*==================== ANIMATION ====================*/
#define LV_USE_ANIMATION    1

/*==================== LOG ====================*/
#define LV_USE_LOG          0

/*==================== ASSERT ====================*/
#define LV_USE_ASSERT_NULL          0
#define LV_USE_ASSERT_MALLOC        0
#define LV_USE_ASSERT_STYLE         0
#define LV_USE_ASSERT_MEM_INTEGRITY 0
#define LV_USE_ASSERT_OBJ           0

/*==================== GPU ====================*/
#define LV_USE_GPU_STM32_DMA2D  0
#define LV_USE_GPU_NXP_PXP      0
#define LV_USE_GPU_NXP_VG_LITE  0
#define LV_USE_GPU_SDL          0

/*==================== FILESYSTEM ====================*/
#define LV_USE_FS_STDIO     0
#define LV_USE_FS_FATFS     0
#define LV_USE_FS_POSIX     1
#define LV_FS_POSIX_LETTER  'S'
#define LV_FS_POSIX_PATH    "/spiffs/"
#define LV_FS_POSIX_CACHE_SIZE 0

/*==================== OTHERS ====================*/
#define LV_USE_SNAPSHOT     0
#define LV_USE_MONKEY       0
#define LV_USE_GRIDNAV      0
#define LV_USE_FRAGMENT     0
#define LV_USE_IMGFONT      0
#define LV_USE_THUMBBAR     0

#define LV_TICK_CUSTOM       1
#define LV_TICK_CUSTOM_INCLUDE <Arduino.h>
#define LV_TICK_CUSTOM_SYS_TIME_EXPR (millis())

#endif /* LV_CONF_H */
