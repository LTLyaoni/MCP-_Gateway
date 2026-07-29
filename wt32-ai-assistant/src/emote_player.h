#pragma once

/*
 * emote_player.h — LVGL GIF表情播放器（已弃用）
 *
 * 旧方案：用lv_gif播放SPIFFS中的GIF文件实现表情动画。
 * 问题：lv_gif只播放一次不循环，LVGL canvas/label无法可靠刷屏。
 * 现改用 emote_gfx 直接GFX方案（帧缓冲+pushImage）。
 * 此文件保留供参考，主程序不使用。
 */

// Include lv_conf.h first so LV_USE_GIF is defined before LVGL internal headers
#include "lv_conf.h"

#include <lvgl.h>
#include "mcp_tools.h"
#include "emote_config.h"

class EmotePlayer {
public:
  EmotePlayer(lv_obj_t *parent, uint16_t size = 120);
  ~EmotePlayer();

  /** Initialize SPIFFS and register LVGL POSIX filesystem driver. Call once in setup(). */
  static bool begin();

  /** Switch animation immediately (anim_now). */
  void playNow(AiEmotion emotion);

  /** Switch animation gracefully (anim_fade). Drains current segment, then transitions. */
  void playFade(AiEmotion emotion);

  /** Get the LVGL widget for positioning/styling. */
  lv_obj_t *getWidget() const { return _widget; }

  /** Process deferred transitions. Call in main loop. */
  void tick();

private:
  enum Segment {
    SEG_IDLE,
    SEG_INTRO,
    SEG_LOOP,
    SEG_TAIL,
  };

  lv_obj_t *_widget;       // Container holding gif or canvas
  lv_obj_t *_gif;          // lv_gif widget (created on demand)
  lv_obj_t *_canvas;       // Fallback canvas (created on demand)
  lv_color_t *_canvas_buf; // Canvas buffer
  uint16_t  _size;

  Segment   _segment;
  AiEmotion _current_emotion;
  AiEmotion _pending_emotion;
  bool      _pending_valid;
  bool      _using_gif;    // true = gif active, false = canvas fallback

  const EmoteClip *_current_clip;

  void loadGif(const char *path);
  void fallbackToCanvas(AiEmotion emotion);
  void startClip(AiEmotion emotion, bool from_intro);
  void transitionToPending();
  void onGifReady();

  static void _gif_ready_cb(lv_event_t *e);
};
