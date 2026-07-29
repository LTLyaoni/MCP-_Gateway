/*
 * emote_gfx.cpp — 直接GFX表情脸动画实现
 *
 * 渲染管线：
 *   帧缓冲(fb_pixel/fb_fillrect等) → 画完整帧 → fb_push()一次性推送屏幕
 *   这样避免逐像素推送导致的闪烁和撕裂。
 *
 * 屏幕布局：表情脸位于(10,40)，120x120像素。
 * 每种表情通过控制眼睛(大小/位置/颜色)和嘴(形状/动画)来区分。
 * 眨眼是所有表情共享的基础动画，每50帧闭眼2帧。
 */

#include "emote_gfx.h"
#include "lgfx_setup.h"
#include <Arduino.h>

/* ---- Layout ---- */
static const int FACE_OX = 10;    /* 表情脸左上角X */
static const int FACE_OY = 40;    /* 表情脸左上角Y */
static const int FACE_SZ = 120;   /* 表情脸尺寸(正方形) */

/* ---- Animation timing ---- */
static const int FRAME_TICKS = 8;     /* 每8个主循环tick刷新一帧: 8*5ms=40ms */
static const int BLINK_INTERVAL = 50; /* 每50帧眨一次眼 */
static const int CYCLE_TICKS = 2000;  /* 自动轮换周期: 2000*5ms=10s */
static const int COOLDOWN_TICKS = 600;/* AI事件后冷却: 600*5ms=3s，期间不自动轮换 */

/* ---- Frame buffer (draw offscreen, push once) ---- */
/* PSRAM分配，120*120*2=28.8KB，避免占用宝贵的内部RAM */
static uint16_t *framebuf = nullptr;

static void fb_init() {
  if (!framebuf) {
    framebuf = (uint16_t *)ps_malloc(FACE_SZ * FACE_SZ * 2);
  }
}

/* Draw pixel into framebuf */
static inline void fb_pixel(int x, int y, uint16_t color) {
  if (x >= 0 && x < FACE_SZ && y >= 0 && y < FACE_SZ)
    framebuf[y * FACE_SZ + x] = color;
}

/* Fill rect in framebuf */
static void fb_fillrect(int x0, int y0, int w, int h, uint16_t color) {
  for (int y = y0; y < y0 + h && y < FACE_SZ; y++)
    for (int x = x0; x < x0 + w && x < FACE_SZ; x++)
      if (x >= 0 && y >= 0) framebuf[y * FACE_SZ + x] = color;
}

/* Fill circle in framebuf */
static void fb_fillcircle(int cx, int cy, int r, uint16_t color) {
  for (int y = -r; y <= r; y++)
    for (int x = -r; x <= r; x++)
      if (x*x + y*y <= r*r) fb_pixel(cx + x, cy + y, color);
}

/* Fill ellipse in framebuf */
static void fb_fillellipse(int cx, int cy, int rx, int ry, uint16_t color) {
  if (rx <= 0 || ry <= 0) return;
  for (int y = -ry; y <= ry; y++)
    for (int x = -rx; x <= rx; x++)
      if ((x*x*ry*ry + y*y*rx*rx) <= rx*rx*ry*ry) fb_pixel(cx + x, cy + y, color);
}

/* Draw line in framebuf (Bresenham) */
static void fb_line(int x0, int y0, int x1, int y1, uint16_t color) {
  int dx = abs(x1 - x0), dy = abs(y1 - y0);
  int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
  int err = dx - dy;
  while (true) {
    fb_pixel(x0, y0, color);
    if (x0 == x1 && y0 == y1) break;
    int e2 = 2 * err;
    if (e2 > -dy) { err -= dy; x0 += sx; }
    if (e2 < dx)  { err += dx; y0 += sy; }
  }
}

/* Push framebuf to screen — 一次性推送，无撕裂 */
static void fb_push() {
  lcd.pushImage(FACE_OX, FACE_OY, FACE_SZ, FACE_SZ, framebuf);
}

/* Colors (RGB565) */
static const uint16_t C_BLK = 0x0000;
static const uint16_t C_WHT = 0xFFFF;
static const uint16_t C_CYN = 0x07FF;
static const uint16_t C_RED = 0xF800;
static const uint16_t C_PRP = 0xFE19; /* 粉色，用于LOVING表情心形眼 */

/* ---- State ---- */
static AiEmotion current_emotion = EMOTION_NORMAL;
static int  cycle_counter   = 0;        /* 自动轮换计时器 */
static int  cycle_emotion   = (int)EMOTION_NORMAL; /* 当前轮换表情编号 */
static int  cooldown_ticks  = 0;        /* AI事件后冷却计时器 */
static int  frame_counter   = 0;        /* 帧内tick计数 */
static int  anim_frame      = 0;        /* 全局动画帧号（递增，驱动周期动画） */

static const char *enames[] = {
  "NORM","HAPP","SAD","ANGR","COOL","SURP","PLAY","LOVE","MUSC","SLEP"
};

/*
 * 画完整一帧表情脸。
 * 所有坐标基于120x120逻辑尺寸，通过s缩放到实际FACE_SZ。
 * frame参数驱动周期动画（眨眼、嘴巴张合、眼泪掉落等）。
 */
static void draw_face_frame(AiEmotion emotion, int frame) {
  float s = FACE_SZ / 120.0f;
  int sz = FACE_SZ;

  /* Clear */
  fb_fillrect(0, 0, sz, sz, C_BLK);

  /* Blink: 每50帧闭眼2帧 */
  bool blink = ((frame % BLINK_INTERVAL) < 2);

  /* Eye positions (默认值，各表情可覆盖) */
  int lx = 38*s, rx = 82*s, ey = 55*s;  /* 左眼/右眼中心Y, 眼睛中心Y */
  int ew = 20*s, eh = 16*s;              /* 眼睛宽/高 */
  uint16_t ecol = C_WHT;

  /* Per-emotion eye config */
  switch (emotion) {
    case EMOTION_HAPPY:     ew=18*s; eh=8*s;  break;  /* 眯眼笑 */
    case EMOTION_ANGRY:     ew=16*s; eh=5*s;  break;  /* 怒目 */
    case EMOTION_SAD:       ew=14*s; eh=8*s;  ey+=4*s; break; /* 下垂眼 */
    case EMOTION_SURPRISED: {                          /* 脉冲放大缩小 */
      int p = (frame % 8 < 4) ? 2*s : 0;
      ew=22*s+p; eh=22*s+p;
      break;
    }
    case EMOTION_COOL:      ew=26*s; eh=6*s;  break;  /* 墨镜窄条眼 */
    case EMOTION_PLAYFUL:   ew=18*s; eh=14*s; lx-=2*s; rx+=2*s; break; /* 斜眼 */
    case EMOTION_LOVING: {                           /* 心形眼脉冲 */
      int p = (frame % 6 < 3) ? 2*s : -1*s;
      ew=20*s+p; eh=20*s+p; ecol=C_PRP;
      break;
    }
    case EMOTION_MUSIC: {                            /* 眼睛左右摇摆 */
      ew=14*s; eh=10*s;
      int sw = ((frame % 8 < 4) ? 3 : -3) * s;
      lx += sw; rx += sw;
      break;
    }
    case EMOTION_SLEEPY:    ew=18*s; eh=3*s;  ey+=3*s; break; /* 眯缝眼 */
    default: break;
  }

  /* Blink: close eyes (所有表情共享的眨眼逻辑) */
  int beh = 3*s;
  if (blink) {
    fb_fillrect(lx - ew/2, ey - beh/2, ew, beh, ecol);
    fb_fillrect(rx - ew/2, ey - beh/2, ew, beh, ecol);
  } else {
    /* Playful wink: 左眼闭右眼开 */
    if (emotion == EMOTION_PLAYFUL && (frame / BLINK_INTERVAL) % 2 == 1 && (frame % BLINK_INTERVAL) < 4) {
      fb_fillrect(lx - ew/2, ey - beh/2, ew, beh, ecol);
      fb_fillrect(rx - ew/2, ey - eh/2, ew, eh, ecol);
    } else {
      fb_fillrect(lx - ew/2, ey - eh/2, ew, eh, ecol);
      fb_fillrect(rx - ew/2, ey - eh/2, ew, eh, ecol);
    }
  }

  /* Angry eyebrows: 每12帧闪现2帧 */
  if (emotion == EMOTION_ANGRY && frame % 12 < 2) {
    fb_fillrect(lx - ew/2 - 4*s, ey - eh/2 - 6*s, ew + 8*s, 3*s, C_WHT);
    fb_fillrect(rx - ew/2 - 4*s, ey - eh/2 - 6*s, ew + 8*s, 3*s, C_WHT);
  }

  /* Cool shine: 墨镜反光，每10帧闪1帧 */
  if (emotion == EMOTION_COOL && frame % 10 == 2) {
    fb_fillrect(lx - ew/2 + 2*s, ey - eh/2 + 1*s, 4*s, 2*s, C_CYN);
    fb_fillrect(rx - ew/2 + 2*s, ey - eh/2 + 1*s, 4*s, 2*s, C_CYN);
  }

  /* Sad tear: 右眼外侧，每16帧掉落3帧 */
  if (emotion == EMOTION_SAD && frame % 16 < 3) {
    fb_fillcircle(rx + ew/2 + 3*s, ey, 2*s, C_CYN);
  }

  /* Mouth (嘴部形状随表情变化) */
  int my = 90*s;
  switch (emotion) {
    case EMOTION_HAPPY: {    /* 笑嘴上下弹动 */
      int open = (frame % 6 < 3) ? 4*s : 2*s;
      fb_line(42*s, 88*s, 60*s, 82*s - open, C_WHT);
      fb_line(60*s, 82*s - open, 78*s, 88*s, C_WHT);
      break;
    }
    case EMOTION_SAD:        /* 倒弧嘴 */
      fb_line(48*s, 92*s, 60*s, 96*s, C_WHT);
      fb_line(60*s, 96*s, 72*s, 92*s, C_WHT);
      break;
    case EMOTION_SURPRISED: { /* O嘴脉冲变化 */
      int r = (frame % 8 < 4) ? 8*s : 6*s;
      fb_fillcircle(60*s, 90*s, r, C_WHT);
      fb_fillcircle(60*s, 90*s, r - 3*s, C_BLK);
      break;
    }
    case EMOTION_ANGRY: {    /* 歪嘴抖动 */
      int tw = (frame % 12 < 2) ? 2*s : 0;
      fb_line(45*s, my + tw, 75*s, my - tw, C_WHT);
      break;
    }
    case EMOTION_COOL:       /* 微笑 */
      fb_line(50*s, my, 65*s, my - 3*s, C_WHT);
      fb_line(65*s, my - 3*s, 75*s, my, C_WHT);
      break;
    case EMOTION_PLAYFUL: {  /* 笑嘴+周期吐舌头 */
      fb_line(42*s, 88*s, 60*s, 82*s, C_WHT);
      fb_line(60*s, 82*s, 78*s, 88*s, C_WHT);
      if (frame % 20 < 6)
        fb_fillcircle(60*s, 90*s, 4*s, C_RED);
      break;
    }
    case EMOTION_LOVING: {   /* 亲吻嘴脉冲 */
      int r = (frame % 6 < 3) ? 5*s : 3*s;
      fb_fillcircle(60*s, 88*s, r, C_WHT);
      break;
    }
    case EMOTION_MUSIC: {    /* 嘴巴张合（配合眼睛摇摆） */
      int open = (frame % 8 < 4) ? 6*s : 2*s;
      fb_fillellipse(60*s, 88*s, 5*s, open, C_WHT);
      break;
    }
    case EMOTION_SLEEPY: {   /* 周期哈欠 + Z字上浮 */
      int yawn = (frame % 40 < 10) ? (frame % 40) * s : 0;
      if (yawn > 0) {
        fb_fillellipse(60*s, 88*s, 6*s, yawn, C_WHT);
      } else {
        fb_line(50*s, my, 70*s, my, C_WHT);
      }
      /* Z's: 两个圆点逐渐上浮，表示睡觉 */
      if (frame % 30 < 15) {
        int zy = 30*s - (frame % 30) * s;
        fb_fillcircle(sz - 10*s, zy, 2*s, C_CYN);
        if (frame % 30 > 5)
          fb_fillcircle(sz - 5*s, zy - 8*s, 3*s, C_CYN);
      }
      break;
    }
    default: // NORMAL: 微笑弧线
      fb_line(50*s, my, 60*s, my - 2*s, C_WHT);
      fb_line(60*s, my - 2*s, 70*s, my, C_WHT);
      break;
  }

  /* Push to screen */
  fb_push();
}

/* ---- Public API ---- */

void emote_gfx_init() {
  fb_init();
  draw_face_frame(EMOTION_NORMAL, 0);
  /* 表情名标签（直接GFX绘制在表情下方） */
  lcd.setTextColor(TFT_YELLOW, TFT_BLACK);
  lcd.setTextSize(1);
  lcd.setCursor(FACE_OX, FACE_OY + FACE_SZ + 4);
  lcd.printf("%-8s", enames[(int)EMOTION_NORMAL]);
}

static AiEmotion last_drawn_emotion = (AiEmotion)-1;

/*
 * AI事件触发时调用，立即切换表情。
 * 重置动画帧和冷却计时器，3秒内不会自动轮换。
 */
void emote_gfx_show(AiEmotion emotion) {
  current_emotion = emotion;
  cycle_emotion = (int)emotion;
  cooldown_ticks = COOLDOWN_TICKS;
  cycle_counter = 0;
  frame_counter = 0;
  anim_frame = 0;
  last_drawn_emotion = (AiEmotion)-1; /* 强制标签更新 */
  draw_face_frame(emotion, 0);
  lcd.setTextColor(TFT_YELLOW, TFT_BLACK);
  lcd.setTextSize(1);
  lcd.setCursor(FACE_OX, FACE_OY + FACE_SZ + 4);
  lcd.printf("%-8s", enames[(int)emotion]);
  last_drawn_emotion = emotion;
}

/*
 * 主循环调用：驱动帧动画和自动轮换。
 *
 * 帧动画：每FRAME_TICKS(8)个tick刷新一帧，更新anim_frame驱动周期动画。
 * 自动轮换：冷却期结束后，每CYCLE_TICKS(2000)个tick换下一个表情。
 * 冷却机制：AI事件触发后COOLDOWN_TICKS(600)个tick内不自动轮换，
 *           防止AI正在说话时表情被自动切走。
 */
void emote_gfx_cycle_tick() {
  frame_counter++;

  if (cooldown_ticks > 0) {
    cooldown_ticks--;
  }

  /* 帧动画：定时刷新 */
  if (frame_counter >= FRAME_TICKS) {
    frame_counter = 0;
    anim_frame++;
    draw_face_frame(current_emotion, anim_frame);

    /* Update name label only on emotion change */
    if (current_emotion != last_drawn_emotion) {
      lcd.setTextColor(TFT_YELLOW, TFT_BLACK);
      lcd.setTextSize(1);
      lcd.setCursor(FACE_OX, FACE_OY + FACE_SZ + 4);
      lcd.printf("%-8s", enames[(int)current_emotion]);
      last_drawn_emotion = current_emotion;
    }
  }

  /* 自动轮换：冷却期结束后计时，到时切换下一个表情 */
  if (cooldown_ticks <= 0) {
    cycle_counter++;
    if (cycle_counter >= CYCLE_TICKS) {
      cycle_counter = 0;
      cycle_emotion = (cycle_emotion + 1) % 10;
      current_emotion = (AiEmotion)cycle_emotion;
      anim_frame = 0;
    }
  }
}
