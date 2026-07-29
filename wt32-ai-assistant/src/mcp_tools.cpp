/*
 * mcp_tools.cpp — 本地MCP工具定义 + AI事件处理
 *
 * 本地工具（通过UART-MCP注册给AI模块，由ESP32直接执行）：
 *   - screen.brightness: PWM控制屏幕背光亮度 0-100
 *   - led.switch: GPIO33 LED开关
 *
 * 远程代理工具（由mcp_proxy模块注册）：
 *   - remote.call: 转发调用到局域网内其他MCP设备
 *
 * AI事件回调 onAiEvent()：
 *   处理AI模块通过UART发来的状态/文字/表情事件，更新共享状态供UI和表情模块使用。
 */
#include "ui.h"
#include "emote_gfx.h"
#include "mcp_proxy.h"
#include <emMCP.h>

extern "C" {
#include "utility/cJSON.h"
}

/* ---- Hardware ---- */
#define BL_PIN  23
#define LED_PIN 33

/* ---- State ---- */
volatile AiState   ai_state   = STATE_SLEEPING;
volatile AiEmotion ai_emotion = EMOTION_SLEEPY;
char               ai_text[256] = "Say '\xe4\xbd\xa0\xe5\xa5\xbd\xe5\xb0\x8f\xe5\xae\x89' to wake me";

static int  current_brightness = 50;
static bool current_led_state  = false;

int  get_brightness() { return current_brightness; }
bool get_led_state()  { return current_led_state; }

/* ---- Tool 1: Screen Brightness ---- */
/* set: AI设置背光亮度0-100，PWM输出到GPIO23 */
/* check: AI查询当前亮度 */
static void brightnessSetHandler(cJSON *params) {
  int val = EmMCP::getParamInt(params, "brightness");
  if (val < 0)   val = 0;
  if (val > 100) val = 100;
  current_brightness = val;
  ledcWrite(0, map(val, 0, 100, 0, 255));
  EmMCP::respondOk();
}

static void brightnessCheckHandler(cJSON *params) {
  char resp[16];
  snprintf(resp, sizeof(resp), "%d", current_brightness);
  EmMCP::respond(resp);
}

/* ---- Tool 2: LED Switch ---- */
/* set: AI控制GPIO33 LED开/关 */
/* check: AI查询LED当前状态 */
static void ledSetHandler(cJSON *params) {
  bool enable = EmMCP::getParamBool(params, "enable");
  current_led_state = enable;
  digitalWrite(LED_PIN, enable ? HIGH : LOW);
  EmMCP::respondOk();
}

static void ledCheckHandler(cJSON *params) {
  EmMCP::respond(current_led_state ? "true" : "false");
}

/* ---- Registration ---- */

extern EmMCP mcp;

/*
 * 注册所有MCP工具到emMCP（本地2个 + 远程代理1个）。
 * 首次setup()和设备变更重注册时都会调用。
 * 重注册前需先调用 mcp.resetTools() 清空旧状态。
 */
void register_mcp_tools() {
  mcp.addTool("screen.brightness", "Control screen brightness")
     .addProperty("brightness", "Brightness level 0-100", EmMCPPropType_Number)
     .onSet(brightnessSetHandler)
     .onCheck(brightnessCheckHandler);

  mcp.addTool("led.switch", "Control LED on/off")
     .addProperty("enable", "true=on, false=off", EmMCPPropType_Boolean)
     .onSet(ledSetHandler)
     .onCheck(ledCheckHandler);

  /* Proxy tool: 统一代理所有远程设备的MCP工具调用 */
  mcp_proxy_register_tool();
}

/* ---- Event Callback ---- */

/* 解析AI模块发来的emotion字符串，映射到内部表情枚举 */
static AiEmotion parse_emotion(const char *e) {
  if (!e) return EMOTION_HAPPY;
  if (strcmp(e, "happy") == 0)    return EMOTION_HAPPY;
  if (strcmp(e, "sad") == 0)      return EMOTION_SAD;
  if (strcmp(e, "angry") == 0)    return EMOTION_ANGRY;
  if (strcmp(e, "cool") == 0)     return EMOTION_COOL;
  if (strcmp(e, "surprised") == 0 || strcmp(e, "shocked") == 0)
    return EMOTION_SURPRISED;
  if (strcmp(e, "winking") == 0 || strcmp(e, "confident") == 0 || strcmp(e, "silly") == 0)
    return EMOTION_PLAYFUL;
  if (strcmp(e, "loving") == 0)   return EMOTION_LOVING;
  return EMOTION_HAPPY;
}

/*
 * onAiEvent — AI模块事件回调
 *
 * 由emMCP在解析UART消息后调用，根据事件类型更新共享状态：
 *   AiMcpText: AI模块发来文字+表情，解析JSON中的state/text/emotion字段
 *             state=1表示AI正在说话，state=0表示AI在监听
 *   AiWake:   AI模块被唤醒，进入LISTENING状态
 *   AiSleep:  AI模块休眠，进入SLEEPING状态
 *   AiStart:  AI模块启动，注册MCP工具
 *   AiWifi*:  AI模块WiFi连接状态变化（AI模块有自己的WiFi，与ESP32独立）
 *
 * 所有状态更新通过volatile共享变量传递给UI/表情模块，
 * 不在此回调中直接操作LVGL（LVGL非线程安全）。
 */
void onAiEvent(EmMCPEvent event, EmMCPPropType type, const char *data) {
  switch (event) {
    case EmMCPEvent_AiMcpText: {
      cJSON *root = cJSON_Parse(data);
      if (!root) break;

      cJSON *state_item = cJSON_GetObjectItem(root, "state");
      if (state_item && state_item->valueint) {
        ai_state = STATE_SPEAKING;

        cJSON *text_item = cJSON_GetObjectItem(root, "text");
        if (text_item && text_item->valuestring) {
          strncpy(ai_text, text_item->valuestring, sizeof(ai_text) - 1);
          ai_text[sizeof(ai_text) - 1] = '\0';
          if (strstr(text_item->valuestring, "play_music")) {
            ai_emotion = EMOTION_MUSIC;
          }
        }

        cJSON *emotion_item = cJSON_GetObjectItem(root, "emotion");
        if (emotion_item && emotion_item->valuestring) {
          ai_emotion = parse_emotion(emotion_item->valuestring);
        } else if (ai_emotion != EMOTION_MUSIC) {
          ai_emotion = EMOTION_HAPPY;
        }
        emote_gfx_show(ai_emotion);
      } else {
        ai_state = STATE_LISTENING;
        strncpy(ai_text, "Listening...", sizeof(ai_text) - 1);
        ai_emotion = EMOTION_NORMAL;
        emote_gfx_show(EMOTION_NORMAL);
      }

      cJSON_Delete(root);
      ui_request_update();
      break;
    }

    case EmMCPEvent_AiWake:
      ai_state = STATE_LISTENING;
      strncpy(ai_text, "Listening...", sizeof(ai_text) - 1);
      ai_emotion = EMOTION_HAPPY;
      emote_gfx_show(EMOTION_HAPPY);
      ui_request_update();
      break;

    case EmMCPEvent_AiSleep:
      ai_state = STATE_SLEEPING;
      strncpy(ai_text, "Say '\xe4\xbd\xa0\xe5\xa5\xbd\xe5\xb0\x8f\xe5\xae\x89' to wake me", sizeof(ai_text) - 1);
      ai_emotion = EMOTION_SLEEPY;
      emote_gfx_show(EMOTION_SLEEPY);
      ui_request_update();
      break;

    case EmMCPEvent_AiStart:
      ai_state = STATE_IDLE;
      strncpy(ai_text, "Starting...", sizeof(ai_text) - 1);
      ai_emotion = EMOTION_NORMAL;
      emote_gfx_show(EMOTION_NORMAL);
      ui_request_update();
      mcp.registerTools();
      break;

    case EmMCPEvent_AiWifiConnected:
      strncpy(ai_text, "WiFi connected", sizeof(ai_text) - 1);
      ui_request_update();
      break;

    case EmMCPEvent_AiWifiDisconnect:
      strncpy(ai_text, "WiFi disconnected", sizeof(ai_text) - 1);
      ui_request_update();
      break;

    default:
      break;
  }
}
