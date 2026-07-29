#pragma once
#include <LovyanGFX.hpp>

/*
 * lgfx_setup.h — WT32-SC01 显示+触控硬件配置
 *
 * WT32-SC01使用ST7796S IPS屏(320x480, 横屏后480x320) + FT6336U触控。
 * LovyanGFX自动检测对此板不可用（ST7796S是只写屏，无法探测ID），
 * 所以必须手动配置所有参数。
 *
 * 总线: HSPI, 40MHz写/16MHz读
 * 显示: ST7796S, MOSI=13, SCLK=14, CS=15, DC=21, RST=22
 * 背光: PWM on GPIO23, 44.1kHz
 * 触控: FT5x06(I2C), SDA=18, SCL=19, INT=39, 地址0x38
 */

class LGFX : public lgfx::LGFX_Device {
public:
  LGFX(void) {
    auto bus = new lgfx::Bus_SPI();
    {
      auto cfg = bus->config();
      cfg.freq_write  = 40000000;
      cfg.freq_read   = 16000000;
      cfg.pin_sclk    = GPIO_NUM_14;
      cfg.pin_mosi    = GPIO_NUM_13;
      cfg.pin_miso    = -1;
      cfg.pin_dc      = GPIO_NUM_21;
      cfg.spi_mode    = 0;
      cfg.spi_3wire   = true;
      cfg.use_lock    = true;
      cfg.spi_host    = HSPI_HOST;
      cfg.dma_channel = 1;
      bus->config(cfg);
    }
    _panel.setBus(bus);

    {
      auto cfg = _panel.config();
      cfg.pin_cs       = GPIO_NUM_15;
      cfg.pin_rst      = GPIO_NUM_22;
      cfg.memory_width  = 320;
      cfg.memory_height = 480;
      cfg.panel_width   = 320;
      cfg.panel_height  = 480;
      cfg.readable      = false;
      cfg.invert        = false;
      cfg.bus_shared    = false;
      _panel.config(cfg);
    }

    auto light = new lgfx::Light_PWM();
    {
      auto cfg = light->config();
      cfg.pin_bl      = GPIO_NUM_23;
      cfg.freq        = 44100;
      cfg.pwm_channel = 7;
      light->config(cfg);
    }
    _panel.light(light);

    auto touch = new lgfx::Touch_FT5x06();
    {
      auto cfg = touch->config();
      cfg.pin_int    = GPIO_NUM_39;
      cfg.pin_sda    = GPIO_NUM_18;
      cfg.pin_scl    = GPIO_NUM_19;
      cfg.i2c_port   = 1;  // I2C_NUM_1
      cfg.x_max      = 319;
      cfg.y_max      = 479;
      cfg.bus_shared = false;
      touch->config(cfg);
    }
    _panel.touch(touch);

    setPanel(&_panel);
  }

private:
  lgfx::Panel_ST7796 _panel;
};

extern LGFX lcd;
