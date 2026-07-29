#pragma once

#include "mcp_tools.h"

/*
 * emote_gfx — 直接GFX表情脸动画
 *
 * 替代旧的emote_player（LVGL GIF方案），因为lv_gif只播放一次不循环，
 * 且LVGL canvas/label无法可靠刷屏。
 *
 * 渲染策略：
 *   - 120x120 RGB565离屏帧缓冲（PSRAM分配）
 *   - 在帧缓冲中画完整一帧，然后一次性lcd.pushImage推送到屏幕
 *   - 必须在lv_timer_handler()之后调用，否则LVGL flush会覆盖
 *
 * 动画调度：
 *   - 默认10秒自动轮换10种表情
 *   - AI事件触发时立即切换，3秒冷却期（不自动轮换）
 *   - 每8个tick(40ms)刷新一帧动画
 */

void emote_gfx_init();                    /* 初始化帧缓冲，画初始表情 */
void emote_gfx_show(AiEmotion emotion);  /* 立即切换表情（AI事件触发） */
void emote_gfx_cycle_tick();             /* 主循环调用：帧动画 + 自动轮换 */
