/*
 * ui.cpp — LVGL界面 + 直接GFX设备列表
 *
 * LVGL和直接GFX共存的要点：
 *   - emote_gfx和设备列表条绕过LVGL，直接用lcd.pushImage/pushColor绘制
 *   - 必须在lv_timer_handler()之后绘制，否则LVGL的flush会覆盖直接GFX内容
 *   - 设备列表条在屏幕最底部(292-320)，不与LVGL控件区域重叠
 */

#include "ui.h"
#include "mcp_tools.h"
#include "emote_gfx.h"
#include "wifi_hub.h"
#include "lgfx_setup.h"
#include <Arduino.h>

/* ---- Widget handles ---- */
static lv_obj_t *scr_main;
static lv_obj_t *lbl_status;          /* 状态栏中央文字 */
static lv_obj_t *lbl_time;            /* 状态栏右侧时间 */
static lv_obj_t *lbl_wifi;            /* 状态栏左侧WiFi图标（可点击切换亮度滑块） */
static lv_obj_t *txt_chat;            /* 右侧聊天文字区 */
static lv_obj_t *lbl_state;           /* 左下方状态文字 */
static lv_obj_t *slider_brightness;   /* 底部亮度滑块（默认隐藏） */

/* ---- Device list: drawn via direct GFX (bypasses LVGL) ---- */
static char s_device_text[128] = "MCP devices: (none)";
static bool s_device_dirty = true;

/* ---- Update flag ---- */
/* 用volatile标志避免在emMCP回调中直接操作LVGL（LVGL非线程安全） */
static volatile bool ui_update_pending = false;

void ui_request_update() {
  ui_update_pending = true;
}

/* ---- Touch callbacks ---- */

extern EmMCP mcp;

/* 点WiFi图标：显示/隐藏亮度滑块 */
static void wifi_event_cb(lv_event_t *e) {
  if (lv_event_get_code(e) == LV_EVENT_CLICKED) {
    if (lv_obj_has_flag(slider_brightness, LV_OBJ_FLAG_HIDDEN)) {
      lv_obj_clear_flag(slider_brightness, LV_OBJ_FLAG_HIDDEN);
    } else {
      lv_obj_add_flag(slider_brightness, LV_OBJ_FLAG_HIDDEN);
    }
  }
}

/* 亮度滑块拖动：实时控制背光PWM */
static void brightness_slider_cb(lv_event_t *e) {
  if (lv_event_get_code(e) == LV_EVENT_VALUE_CHANGED) {
    int val = lv_slider_get_value(slider_brightness);
    ledcWrite(0, map(val, 0, 100, 0, 255));
  }
}

/* ---- UI init ---- */

void ui_init() {
  scr_main = lv_scr_act();
  lv_obj_set_style_bg_color(scr_main, lv_color_black(), LV_PART_MAIN);

  /* Status bar (top 30px) */
  lv_obj_t *status_bar = lv_obj_create(scr_main);
  lv_obj_set_size(status_bar, 480, 30);
  lv_obj_align(status_bar, LV_ALIGN_TOP_MID, 0, 0);
  lv_obj_set_style_bg_color(status_bar, lv_color_hex(0x1a1a2e), LV_PART_MAIN);
  lv_obj_set_style_border_width(status_bar, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_all(status_bar, 2, LV_PART_MAIN);
  lv_obj_clear_flag(status_bar, LV_OBJ_FLAG_SCROLLABLE);

  lbl_wifi = lv_label_create(status_bar);
  lv_label_set_text(lbl_wifi, LV_SYMBOL_WIFI);
  lv_obj_set_style_text_color(lbl_wifi, lv_color_hex(0x4fc3f7), LV_PART_MAIN);
  lv_obj_align(lbl_wifi, LV_ALIGN_LEFT_MID, 10, 0);
  lv_obj_add_event_cb(lbl_wifi, wifi_event_cb, LV_EVENT_CLICKED, NULL);
  lv_obj_add_flag(lbl_wifi, LV_OBJ_FLAG_CLICKABLE);

  lbl_status = lv_label_create(status_bar);
  lv_label_set_text(lbl_status, "Sleeping");
  lv_obj_set_style_text_color(lbl_status, lv_color_white(), LV_PART_MAIN);
  lv_obj_align(lbl_status, LV_ALIGN_CENTER, 0, 0);

  lbl_time = lv_label_create(status_bar);
  lv_label_set_text(lbl_time, "");
  lv_obj_set_style_text_color(lbl_time, lv_color_hex(0x888888), LV_PART_MAIN);
  lv_obj_align(lbl_time, LV_ALIGN_RIGHT_MID, -10, 0);

  /* State label (below face area drawn by direct GFX) */
  lbl_state = lv_label_create(scr_main);
  lv_label_set_text(lbl_state, "Sleeping");
  lv_obj_set_style_text_color(lbl_state, lv_color_hex(0xaaaaaa), LV_PART_MAIN);
  lv_obj_align(lbl_state, LV_ALIGN_TOP_LEFT, 10, 170);

  /* Chat area (right, 290x250) */
  txt_chat = lv_textarea_create(scr_main);
  lv_obj_set_size(txt_chat, 290, 250);
  lv_obj_align(txt_chat, LV_ALIGN_TOP_RIGHT, -10, 40);
  lv_textarea_set_text(txt_chat, "Say '\xe4\xbd\xa0\xe5\xa5\xbd\xe5\xb0\x8f\xe5\xae\x89' to wake me");
  lv_obj_set_style_bg_color(txt_chat, lv_color_hex(0x16213e), LV_PART_MAIN);
  lv_obj_set_style_text_color(txt_chat, lv_color_white(), LV_PART_MAIN);
  lv_obj_set_style_border_color(txt_chat, lv_color_hex(0x0f3460), LV_PART_MAIN);
  lv_obj_set_style_border_width(txt_chat, 1, LV_PART_MAIN);
  lv_textarea_set_cursor_click_pos(txt_chat, false);
  lv_obj_clear_flag(txt_chat, LV_OBJ_FLAG_SCROLL_ELASTIC);

  /* Brightness slider (bottom, hidden by default) */
  slider_brightness = lv_slider_create(scr_main);
  lv_obj_set_size(slider_brightness, 200, 12);
  lv_obj_align(slider_brightness, LV_ALIGN_BOTTOM_MID, 0, -20);
  lv_slider_set_range(slider_brightness, 0, 100);
  lv_slider_set_value(slider_brightness, get_brightness(), LV_ANIM_OFF);
  lv_obj_add_flag(slider_brightness, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_event_cb(slider_brightness, brightness_slider_cb, LV_EVENT_VALUE_CHANGED, NULL);

  /* Device list is NOT an LVGL widget — it's drawn by direct GFX
   * in ui_gfx_draw_devices() to avoid conflict with emote_gfx. */
}

void ui_set_wifi_connected(bool connected) {
  if (lbl_wifi) {
    lv_obj_set_style_text_color(lbl_wifi,
      connected ? lv_color_hex(0x4fc3f7) : lv_color_hex(0x666666),
      LV_PART_MAIN);
  }
}

/* ---- MCP device list: direct GFX rendering ---- */

/* 设备列表区域：屏幕最底部一行，不与LVGL控件重叠 */
#define DEV_LIST_X      0
#define DEV_LIST_Y      292
#define DEV_LIST_W      480
#define DEV_LIST_H      28

void ui_update_device_list() {
  int count = wifi_hub_device_count();

  if (count == 0) {
    snprintf(s_device_text, sizeof(s_device_text), "MCP devices: (none)");
  } else {
    int pos = snprintf(s_device_text, sizeof(s_device_text),
                       "MCP devices(%d):", count);
    for (int i = 0; i < count && pos < (int)sizeof(s_device_text) - 32; i++) {
      const McpDevice *dev = wifi_hub_get_device(i);
      if (!dev) break;
      pos += snprintf(s_device_text + pos, sizeof(s_device_text) - pos,
                      " %s", dev->name);
    }
  }

  s_device_dirty = true;
  Serial.printf("[UI] device list updated: '%s'\n", s_device_text);
}

/*
 * 直接GFX绘制设备列表条。
 * 必须在emote_gfx_cycle_tick()之后调用，否则会被emote_gfx的pushImage覆盖。
 * 用dirty标记避免每帧都重绘（SPI写入耗时）。
 */
void ui_gfx_draw_devices() {
  if (!s_device_dirty) return;
  s_device_dirty = false;

  /* Background: black */
  lcd.startWrite();
  lcd.setAddrWindow(DEV_LIST_X, DEV_LIST_Y, DEV_LIST_W, DEV_LIST_H);
  uint16_t bg = 0x0000;
  for (int i = 0; i < DEV_LIST_W * DEV_LIST_H; i++) {
    lcd.pushColor(bg);
  }
  lcd.endWrite();

  /* Text: light blue on black */
  lcd.setTextColor(TFT_CYAN, TFT_BLACK);
  lcd.setTextSize(1);
  lcd.setCursor(DEV_LIST_X + 6, DEV_LIST_Y + 6);
  lcd.print(s_device_text);
}

/* ---- Periodic UI update ---- */

/*
 * 根据共享状态（ai_state/ai_emotion/ai_text）刷新LVGL控件。
 * 由主循环调用，检测ui_update_pending标志。
 * 标志由emMCP回调通过ui_request_update()设置，避免回调中直接操作LVGL。
 */
void ui_update_loop() {
  if (!ui_update_pending) return;
  ui_update_pending = false;

  const char *state_str;
  switch (ai_state) {
    case STATE_SLEEPING:  state_str = "Sleeping"; break;
    case STATE_LISTENING: state_str = "Listening..."; break;
    case STATE_SPEAKING:  state_str = "Speaking..."; break;
    case STATE_IDLE:      state_str = "Idle"; break;
    default:              state_str = ""; break;
  }
  lv_label_set_text(lbl_state, state_str);
  lv_label_set_text(lbl_status, state_str);

  lv_textarea_set_text(txt_chat, ai_text);

  lv_slider_set_value(slider_brightness, get_brightness(), LV_ANIM_OFF);
}
