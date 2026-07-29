#pragma once

#include <cstddef>
#include "mcp_tools.h"

/*
 * emote_config.h — GIF表情动画剪辑定义（旧方案，已弃用）
 *
 * 旧方案(emote_player)使用LVGL的lv_gif播放SPIFFS中的GIF文件，
 * 但lv_gif只播放一次不循环，且canvas/label无法可靠刷屏。
 * 现已改用emote_gfx直接GFX方案，此文件仅保留供参考。
 *
 * 每个EmoteClip定义一个表情的GIF段序列：
 *   - LOOP: 单个循环GIF
 *   - INTRO_LOOP_TAIL: 入场(1次) → 循环(无限) → 退场(1次)
 */

enum EmoteSegmentPlan {
  EMOTE_PLAN_LOOP,             // Single looping GIF
  EMOTE_PLAN_INTRO_LOOP_TAIL,  // intro(1x) -> loop(inf) -> tail(1x)
};

struct EmoteClip {
  const char *name;            // Display name
  const char *intro_path;      // SPIFFS path for intro GIF (NULL if none)
  const char *loop_path;       // SPIFFS path for loop GIF (required)
  const char *tail_path;       // SPIFFS path for tail GIF (NULL if none)
  EmoteSegmentPlan plan;
};

// Indexed by AiEmotion enum values
static const EmoteClip kEmoteClips[] = {
  [EMOTION_NORMAL]    = {"Normal",    NULL,                "S:emotes/normal_loop.gif",    NULL, EMOTE_PLAN_LOOP},
  [EMOTION_HAPPY]     = {"Happy",     "S:emotes/happy_intro.gif",  "S:emotes/happy_loop.gif",  NULL, EMOTE_PLAN_INTRO_LOOP_TAIL},
  [EMOTION_SAD]       = {"Sad",       "S:emotes/sad_intro.gif",    "S:emotes/sad_loop.gif",    NULL, EMOTE_PLAN_INTRO_LOOP_TAIL},
  [EMOTION_ANGRY]     = {"Angry",     NULL,                "S:emotes/angry_loop.gif",     NULL, EMOTE_PLAN_LOOP},
  [EMOTION_COOL]      = {"Cool",      NULL,                "S:emotes/cool_loop.gif",      NULL, EMOTE_PLAN_LOOP},
  [EMOTION_SURPRISED] = {"Surprised", "S:emotes/surprised_intro.gif", "S:emotes/surprised_loop.gif", NULL, EMOTE_PLAN_INTRO_LOOP_TAIL},
  [EMOTION_PLAYFUL]   = {"Playful",   NULL,                "S:emotes/playful_loop.gif",   NULL, EMOTE_PLAN_LOOP},
  [EMOTION_LOVING]    = {"Loving",    "S:emotes/loving_intro.gif", "S:emotes/loving_loop.gif", NULL, EMOTE_PLAN_INTRO_LOOP_TAIL},
  [EMOTION_MUSIC]     = {"Music",     NULL,                "S:emotes/music_loop.gif",     NULL, EMOTE_PLAN_LOOP},
  [EMOTION_SLEEPY]    = {"Sleepy",    NULL,                "S:emotes/sleepy_loop.gif",    NULL, EMOTE_PLAN_LOOP},
};

static const size_t kEmoteClipCount = sizeof(kEmoteClips) / sizeof(kEmoteClips[0]);
