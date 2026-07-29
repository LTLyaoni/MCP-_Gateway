/*
 * main.cpp — WT32 AI Assistant 主程序
 *
 * 硬件：WT32-SC01 (ESP32-WROVER-B, 4MB Flash/8MB PSRAM) + Ai-WV01-32S-Kit AI模块
 * 显示：480x320 ST7796S IPS屏 + FT6336U触控
 *
 * 通信链路：
 *   1. UART-MCP (Serial1, TX=4/RX=27, 115200) — 与AI模块通信，注册工具、收发指令
 *   2. WiFi HTTP Hub (端口8080) — 局域网内MCP设备注册中心
 *   3. HTTP转发 — 远程设备MCP工具调用的代理转发
 *
 * 启动顺序：硬件初始化 → WiFi Hub → emMCP(注册工具) → UI → 表情 → 唤醒AI
 */

#include <Arduino.h>
#include <lvgl.h>
#include <SPIFFS.h>
#include "lgfx_setup.h"
#include "ui.h"
#include "mcp_tools.h"
#include "emote_gfx.h"
#include "wifi_hub.h"
#include "mcp_proxy.h"
#include <emMCP.h>

/* ---- Display ---- */
LGFX lcd;
static lv_disp_draw_buf_t draw_buf;
static lv_color_t *buf1;
static lv_color_t *buf2;
static lv_disp_drv_t disp_drv;
static lv_indev_drv_t indev_drv;

/* ---- AI module UART ---- */
#define AI_TX_PIN 4
#define AI_RX_PIN 27
#define BL_PIN    23
#define LED_PIN   33

EmMCP mcp(Serial1, 512);

/* ---- LVGL flush callback ---- */
/* LVGL渲染完成后调用：将像素数据通过SPI推送到ST7796S屏 */
static void my_disp_flush(lv_disp_drv_t *disp, const lv_area_t *area, lv_color_t *color_p) {
  uint32_t w = area->x2 - area->x1 + 1;
  uint32_t h = area->y2 - area->y1 + 1;
  lcd.startWrite();
  lcd.setAddrWindow(area->x1, area->y1, w, h);
  lcd.pushPixels((uint16_t *)&color_p->full, w * h, true);
  lcd.endWrite();
  lv_disp_flush_ready(disp);  /* 通知LVGL flush完成，可继续渲染下一帧 */
}

/* ---- LVGL touch callback ---- */
/* LVGL定期调用：读取FT6336U触控数据，转换为LVGL坐标 */
static void my_touchpad_read(lv_indev_drv_t *indev_driver, lv_indev_data_t *data) {
  uint16_t touchX, touchY;
  bool touched = lcd.getTouch(&touchX, &touchY);
  if (touched) {
    data->state = LV_INDEV_STATE_PR;
    data->point.x = touchX;
    data->point.y = touchY;
  } else {
    data->state = LV_INDEV_STATE_REL;
  }
}

/* ---- LVGL init ---- */
/*
 * 双缓冲PSRAM分配：480*48像素*2缓冲 ≈ 90KB，PSRAM容量充裕(8MB)。
 * 双缓冲让LVGL写一个缓冲的同时SPI推送另一个，减少撕裂。
 */
static void lvgl_init() {
  lcd.init();
  lcd.setRotation(1);
  lcd.setBrightness(128);
  lcd.fillScreen(TFT_BLACK);

  lv_init();

  uint32_t buf_size = 480 * 48;
  buf1 = (lv_color_t *)ps_malloc(buf_size * sizeof(lv_color_t));
  buf2 = (lv_color_t *)ps_malloc(buf_size * sizeof(lv_color_t));
  lv_disp_draw_buf_init(&draw_buf, buf1, buf2, buf_size);

  lv_disp_drv_init(&disp_drv);
  disp_drv.hor_res = 480;
  disp_drv.ver_res = 320;
  disp_drv.flush_cb = my_disp_flush;
  disp_drv.draw_buf = &draw_buf;
  lv_disp_drv_register(&disp_drv);

  lv_indev_drv_init(&indev_drv);
  indev_drv.type = LV_INDEV_TYPE_POINTER;
  indev_drv.read_cb = my_touchpad_read;
  lv_indev_drv_register(&indev_drv);
}

/* ---- Setup ---- */
/*
 * 初始化顺序很重要：
 *   1. Serial — 调试输出
 *   2. LVGL — 显示驱动（后续所有UI/表情操作依赖lcd对象）
 *   3. PWM/LED — 硬件控制
 *   4. WiFi Hub — 网络服务（与AI模块WiFi独立）
 *   5. emMCP — AI模块通信（注册本地+代理工具）
 *   6. UI — LVGL控件创建
 *   7. emote_gfx — 表情动画初始化
 *   8. mcp_proxy — 远程设备代理初始化
 *   9. wakeUp — 唤醒AI模块开始工作
 */
void setup() {
  Serial.begin(115200);

  /* Display + LVGL */
  lvgl_init();

  /* Backlight PWM */
  ledcSetup(0, 5000, 8);
  ledcAttachPin(BL_PIN, 0);
  ledcWrite(0, 128);

  /* LED pin */
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);

  /* WiFi Hub (ESP32's own WiFi, separate from AI module) */
  wifi_hub_init("NTG@GZ", "Ntt@2021!");

  /* AI module UART + emMCP */
  Serial1.begin(115200, SERIAL_8N1, AI_RX_PIN, AI_TX_PIN);
  EmMCP::setDebugSerial(&Serial);

  mcp.begin();
  register_mcp_tools();   /* 注册本地工具(screen.brightness, led.switch) + 代理工具(remote.call) */
  mcp.registerTools();    /* 通过UART发送工具列表给AI模块 */
  mcp.onEvent(onAiEvent); /* 设置AI事件回调 */

  /* UI */
  ui_init();

  /* Emote face (direct GFX) */
  emote_gfx_init();

  /* MCP Proxy for remote device tool forwarding */
  mcp_proxy_init();

  /* Wake AI module */
  mcp.wakeUp(30);

  Serial.println("WT32 AI Assistant ready");
}

/* ---- Loop ---- */
/*
 * 主循环执行顺序：
 *   1. wifi_hub_loop()    — HTTP服务器 + WiFi重连
 *   2. mcp.loop(5)        — 解析UART-MCP消息（5ms tick）
 *   3. 设备变更检测        — resetTools + 重注册工具列表给AI模块
 *   4. mcp_proxy_loop()   — 处理代理队列，HTTP转发远程工具调用
 *   5. ui_update_loop()   — 刷新LVGL控件
 *   6. lv_timer_handler() — LVGL渲染
 *   7. emote_gfx_cycle_tick() — 表情动画帧
 *   8. ui_gfx_draw_devices()  — 设备列表条（必须在LVGL渲染之后，否则会被覆盖）
 *
 * 注意: mcp_proxy_loop() 中的HTTP请求是阻塞调用（最长3秒），
 * 每次循环只处理1个请求，期间LVGL/UART暂停服务。
 */
void loop() {
  wifi_hub_loop();
  mcp.loop(5);

  /* 设备增删时触发：清空emMCP工具表 → 重新注册本地+代理工具 → 发送给AI模块 */
  if (mcp_proxy_needs_reregister()) {
    Serial.println("[Main] Re-registering MCP tools with AI module");
    mcp.resetTools();
    register_mcp_tools();
    mcp.registerTools();
    mcp_proxy_clear_reregister();
  }

  /* 处理代理请求：从队列取1个，HTTP转发到目标设备，响应回传AI模块 */
  mcp_proxy_loop();

  ui_update_loop();
  lv_timer_handler();
  emote_gfx_cycle_tick();
  ui_gfx_draw_devices();    /* Direct GFX: draw device list AFTER emote_gfx */
  delay(5);
}
