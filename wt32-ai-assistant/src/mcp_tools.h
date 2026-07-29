#pragma once

#include <Arduino.h>
#include <emMCP.h>

/*
 * mcp_tools.h — AI助手共享状态 + 工具注册接口
 *
 * 共享状态：被emMCP回调写入，被UI/表情模块读取。
 * 所有变量用volatile因为跨emMCP回调(中断上下文)和主循环访问。
 *
 * AiState: AI模块当前工作状态（休眠/监听/说话/空闲）
 * AiEmotion: 当前表情（10种，与emote_gfx/emote_config对齐）
 */

enum AiState {
  STATE_SLEEPING = 0,
  STATE_LISTENING,
  STATE_SPEAKING,
  STATE_IDLE,
};

enum AiEmotion {
  EMOTION_NORMAL = 0,
  EMOTION_HAPPY,
  EMOTION_SAD,
  EMOTION_ANGRY,
  EMOTION_COOL,
  EMOTION_SURPRISED,
  EMOTION_PLAYFUL,
  EMOTION_LOVING,
  EMOTION_MUSIC,
  EMOTION_SLEEPY,
};

extern volatile AiState   ai_state;
extern volatile AiEmotion ai_emotion;
extern char               ai_text[256];

int  get_brightness();
bool get_led_state();

void register_mcp_tools();  /* 注册本地+代理MCP工具到emMCP */

/*
 * onAiEvent — emMCP事件回调
 * 处理AI模块通过UART发来的状态/文字/表情事件。
 * 声明符合EmMCPEventCallback签名: (event, type, data)。
 */
void onAiEvent(EmMCPEvent event, EmMCPPropType type, const char *data);
