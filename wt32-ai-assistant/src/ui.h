#pragma once

#include <lvgl.h>

/*
 * ui模块 — LVGL UI控件管理
 *
 * 布局（480x320横屏）：
 *   - 顶部30px状态栏：WiFi图标、状态文字、时间
 *   - 左侧10,40起120x120：表情脸（由emote_gfx直接GFX绘制，非LVGL）
 *   - 状态标签（170,y）：Sleeping/Listening/Speaking/Idle
 *   - 右侧290x250聊天文字区
 *   - 底部隐藏式亮度滑块（点WiFi图标切换显示）
 *   - 最底部28px：MCP设备列表（直接GFX绘制，非LVGL）
 *
 * 注意：表情脸和设备列表不通过LVGL，因为LVGL canvas/label更新无法可靠刷屏，
 * 且LVGL的flush会覆盖直接GFX绘制的内容。所以这两块用lcd.pushImage直接推送。
 */

void ui_init();                /* 初始化所有LVGL控件 */
void ui_request_update();      /* 请求刷新（设置标志，主循环中处理） */
void ui_update_loop();         /* 主循环调用：根据共享状态刷新控件 */
void ui_set_wifi_connected(bool connected); /* WiFi连接状态变化时更新图标颜色 */
void ui_update_device_list();  /* 设备列表变化时更新文本（标记dirty） */
void ui_gfx_draw_devices();    /* 直接GFX绘制设备列表条（主循环中emote_gfx之后调用） */
