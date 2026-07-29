#include "emote_player.h"
#include <Arduino.h>
#include <SPIFFS.h>
#include <src/extra/libs/gif/lv_gif.h>

/* ---- Static init ---- */

static bool s_fs_registered = false;

bool EmotePlayer::begin() {
  if (!SPIFFS.begin(true)) {
    Serial.println("[EmotePlayer] SPIFFS mount failed");
    return false;
  }
  Serial.printf("[EmotePlayer] SPIFFS: %uKB total, %uKB used\n",
                SPIFFS.totalBytes() / 1024, SPIFFS.usedBytes() / 1024);

  if (!s_fs_registered) {
    // LVGL POSIX FS driver is auto-registered when LV_USE_FS_POSIX=1
    // and LV_FS_POSIX_LETTER is set. No manual registration needed.
    s_fs_registered = true;
  }
  return true;
}

/* ---- Constructor / Destructor ---- */

EmotePlayer::EmotePlayer(lv_obj_t *parent, uint16_t size)
    : _widget(nullptr), _gif(nullptr), _canvas(nullptr), _canvas_buf(nullptr),
      _size(size), _segment(SEG_IDLE), _current_emotion(EMOTION_SLEEPY),
      _pending_emotion(EMOTION_NORMAL), _pending_valid(false), _using_gif(false),
      _current_clip(nullptr) {
  _widget = lv_obj_create(parent);
  lv_obj_set_size(_widget, size, size);
  lv_obj_set_style_bg_color(_widget, lv_color_black(), LV_PART_MAIN);
  lv_obj_set_style_border_width(_widget, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_all(_widget, 0, LV_PART_MAIN);
  lv_obj_clear_flag(_widget, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(_widget, LV_OBJ_FLAG_CLICKABLE);

  // Start with canvas fallback
  fallbackToCanvas(EMOTION_SLEEPY);
}

EmotePlayer::~EmotePlayer() {
  if (_canvas_buf) {
    free(_canvas_buf);
    _canvas_buf = nullptr;
  }
}

/* ---- GIF loading ---- */

void EmotePlayer::loadGif(const char *path) {
  Serial.printf("[EmotePlayer] loadGif: %s\n", path);

  if (!_gif) {
    // Remove canvas if present
    if (_canvas) {
      lv_obj_del(_canvas);
      _canvas = nullptr;
      if (_canvas_buf) { free(_canvas_buf); _canvas_buf = nullptr; }
    }
    _gif = lv_gif_create(_widget);
    lv_obj_set_size(_gif, _size, _size);
    lv_obj_add_event_cb(_gif, _gif_ready_cb, LV_EVENT_READY, this);
  }

  lv_gif_set_src(_gif, path);

  // Check if GIF opened successfully
  lv_gif_t *gif_obj = (lv_gif_t *)_gif;
  if (!gif_obj->gif) {
    Serial.printf("[EmotePlayer] GIF decode failed: %s\n", path);
    lv_obj_del(_gif);
    _gif = nullptr;
    _using_gif = false;
    fallbackToCanvas(_current_emotion);
    return;
  }

  _using_gif = true;
  Serial.printf("[EmotePlayer] GIF loaded OK: %s\n", path);
}

/* ---- Canvas fallback (primitive face drawing) ---- */

static void draw_primitive_face(lv_obj_t *canvas, lv_color_t *buf, uint16_t size, AiEmotion emotion) {
  lv_canvas_set_buffer(canvas, buf, size, size, LV_IMG_CF_TRUE_COLOR);
  lv_canvas_fill_bg(canvas, lv_color_black(), LV_OPA_COVER);

  lv_draw_rect_dsc_t eye_dsc;
  lv_draw_rect_dsc_init(&eye_dsc);
  eye_dsc.bg_color = lv_color_white();
  eye_dsc.radius = 4;

  // Scale coordinates from 120x120 to actual size
  float s = size / 120.0f;
  int lx = 38 * s, rx = 82 * s, ey = 55 * s;
  int ew = 20 * s, eh = 16 * s;

  switch (emotion) {
    case EMOTION_HAPPY:    ew = 18*s; eh = 8*s;  eye_dsc.radius = 4*s; break;
    case EMOTION_ANGRY:    ew = 16*s; eh = 5*s;  eye_dsc.radius = 1*s; break;
    case EMOTION_SAD:      ew = 14*s; eh = 8*s;  ey += 4*s; eye_dsc.radius = 3*s; break;
    case EMOTION_SURPRISED: ew = 22*s; eh = 22*s; eye_dsc.radius = 11*s; break;
    case EMOTION_COOL:     ew = 26*s; eh = 6*s;  eye_dsc.radius = 3*s; break;
    case EMOTION_PLAYFUL:  ew = 18*s; eh = 14*s; eye_dsc.radius = 7*s; lx -= 2*s; rx += 2*s; break;
    case EMOTION_LOVING:   ew = 20*s; eh = 20*s; eye_dsc.radius = 10*s; eye_dsc.bg_color = lv_color_hex(0xFF69B4); break;
    case EMOTION_MUSIC:    ew = 14*s; eh = 10*s; eye_dsc.radius = 5*s; lx -= 3*s; rx += 3*s; break;
    case EMOTION_SLEEPY:   ew = 18*s; eh = 3*s;  eye_dsc.radius = 1*s; ey += 3*s; break;
    default: break;
  }

  lv_canvas_draw_rect(canvas, lx - ew/2, ey - eh/2, ew, eh, &eye_dsc);
  lv_canvas_draw_rect(canvas, rx - ew/2, ey - eh/2, ew, eh, &eye_dsc);

  lv_draw_line_dsc_t mouth_dsc;
  lv_draw_line_dsc_init(&mouth_dsc);
  mouth_dsc.color = lv_color_white();
  mouth_dsc.width = 2 * s;
  mouth_dsc.round_start = 1;
  mouth_dsc.round_end = 1;

  lv_point_t pts[2];
  switch (emotion) {
    case EMOTION_HAPPY:
    case EMOTION_PLAYFUL:
    case EMOTION_LOVING:
      pts[0] = {(lv_coord_t)(42*s), (lv_coord_t)(88*s)};
      pts[1] = {(lv_coord_t)(60*s), (lv_coord_t)(82*s)};
      lv_canvas_draw_line(canvas, pts, 2, &mouth_dsc);
      pts[0] = {(lv_coord_t)(60*s), (lv_coord_t)(82*s)};
      pts[1] = {(lv_coord_t)(78*s), (lv_coord_t)(88*s)};
      lv_canvas_draw_line(canvas, pts, 2, &mouth_dsc);
      break;
    case EMOTION_SAD:
      pts[0] = {(lv_coord_t)(48*s), (lv_coord_t)(92*s)};
      pts[1] = {(lv_coord_t)(60*s), (lv_coord_t)(96*s)};
      lv_canvas_draw_line(canvas, pts, 2, &mouth_dsc);
      pts[0] = {(lv_coord_t)(60*s), (lv_coord_t)(96*s)};
      pts[1] = {(lv_coord_t)(72*s), (lv_coord_t)(92*s)};
      lv_canvas_draw_line(canvas, pts, 2, &mouth_dsc);
      break;
    case EMOTION_SURPRISED:
      eye_dsc.bg_color = lv_color_white();
      eye_dsc.radius = 6 * s;
      lv_canvas_draw_rect(canvas, 53*s, 84*s, 14*s, 12*s, &eye_dsc);
      break;
    default:
      pts[0] = {(lv_coord_t)(50*s), (lv_coord_t)(90*s)};
      pts[1] = {(lv_coord_t)(70*s), (lv_coord_t)(90*s)};
      lv_canvas_draw_line(canvas, pts, 2, &mouth_dsc);
      break;
  }
}

void EmotePlayer::fallbackToCanvas(AiEmotion emotion) {
  Serial.printf("[EmotePlayer] fallbackToCanvas: emotion=%d\n", (int)emotion);
  if (_gif) {
    lv_obj_del(_gif);
    _gif = nullptr;
  }

  if (!_canvas) {
    _canvas_buf = (lv_color_t *)ps_malloc(LV_CANVAS_BUF_SIZE_TRUE_COLOR(_size, _size));
    _canvas = lv_canvas_create(_widget);
    lv_obj_set_size(_canvas, _size, _size);
  }

  draw_primitive_face(_canvas, _canvas_buf, _size, emotion);
  _using_gif = false;
  _segment = SEG_LOOP;
}

/* ---- Clip playback ---- */

void EmotePlayer::startClip(AiEmotion emotion, bool from_intro) {
  Serial.printf("[EmotePlayer] startClip: emotion=%d, from_intro=%d\n", (int)emotion, from_intro);
  if ((size_t)emotion >= kEmoteClipCount) emotion = EMOTION_NORMAL;

  _current_emotion = emotion;
  _current_clip = &kEmoteClips[emotion];

  if (from_intro && _current_clip->intro_path) {
    loadGif(_current_clip->intro_path);
    if (_using_gif) {
      _segment = SEG_INTRO;
      return;
    }
    // Fallback already handled in loadGif
    return;
  }

  loadGif(_current_clip->loop_path);
  if (_using_gif) {
    _segment = SEG_LOOP;
  }
}

/* ---- Public API ---- */

void EmotePlayer::playNow(AiEmotion emotion) {
  Serial.printf("[EmotePlayer] playNow: emotion=%d\n", (int)emotion);
  _pending_valid = false;
  startClip(emotion, true);
}

void EmotePlayer::playFade(AiEmotion emotion) {
  if (!_using_gif) {
    // Canvas fallback: just switch immediately
    playNow(emotion);
    return;
  }

  if (_segment == SEG_INTRO) {
    // Still in intro, can't fade gracefully, just switch
    playNow(emotion);
    return;
  }

  if (emotion == _current_emotion) return;

  // Set pending; current loop will continue until GIF naturally finishes
  // or until tick() processes the transition
  _pending_emotion = emotion;
  _pending_valid = true;

  // For simple loop clips, transition immediately since there's no tail
  if (_segment == SEG_LOOP && !_current_clip->tail_path) {
    transitionToPending();
  }
  // If there's a tail, we'd load it here. For now all clips have no tail.
}

void EmotePlayer::transitionToPending() {
  if (!_pending_valid) return;
  _pending_valid = false;
  startClip(_pending_emotion, true);
}

/* ---- GIF ready callback ---- */

void EmotePlayer::onGifReady() {
  if (!_using_gif) return;

  switch (_segment) {
    case SEG_INTRO:
      // Intro finished, start loop
      loadGif(_current_clip->loop_path);
      if (_using_gif) _segment = SEG_LOOP;
      break;

    case SEG_TAIL:
      // Tail finished, transition to pending
      transitionToPending();
      break;

    case SEG_LOOP:
      // Loop GIF finished one cycle, restart or transition
      if (_pending_valid) {
        transitionToPending();
      } else {
        // Restart the loop without reloading from disk
        lv_gif_restart(_gif);
      }
      break;

    default:
      break;
  }
}

void EmotePlayer::_gif_ready_cb(lv_event_t *e) {
  EmotePlayer *self = (EmotePlayer *)lv_event_get_user_data(e);
  if (self) self->onGifReady();
}

/* ---- Tick ---- */

void EmotePlayer::tick() {
  // No deferred processing needed currently.
  // All transitions happen in onGifReady() or directly in playNow/playFade.
}
