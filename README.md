# MCP Gateway

A monorepo of embedded MCP (Model Context Protocol) libraries and firmware that bridge AI voice modules to microcontrollers and IoT devices over UART.

## Projects

### [emMCP](./emMCP) — C Library for MCU-MCP Communication

Pure C (C99) library implementing the [Ai-Thinker UART-MCP protocol](https://docs.ai-thinker.com/uart_mcp/). Enables any MCU with a UART to register custom MCP tools and have an AI agent invoke them. Minimal footprint: 62 bytes RAM, 1.7 KB flash.

- CMake build, bare-metal / FreeRTOS / RT-Thread
- Primary target: STM32 (F1xx, F4xx), portable to any UART-capable MCU
- 9 example projects included

### [emMCP-arduino](./emMCP-arduino) — Arduino Wrapper for emMCP

Arduino library wrapping the emMCP C core with a fluent C++ API. Register tools with `addTool().addProperty().onSet().onCheck()` chaining.

- Supports ESP32, STM32, AVR, SAMD Arduino cores
- PSRAM-aware allocation on ESP32
- Includes LED control and sensor reader examples

### [esp_emote_gfx](./esp_emote_gfx) — Embedded Emote Graphics Engine

Espressif's lightweight software-rendered UI/animation library for compact embedded displays. Features a motion scene system for path-driven character animation, mesh image deformation, and frame-by-frame EAF animation playback.

- ESP-IDF 5.0+ component (Apache 2.0)
- RGB565 software blend pipeline with edge anti-aliasing
- Widgets: image, mesh image, label (FreeType/bitmap), button, QR code, animation
- Targets ESP-Box, ESP32-P4 Function EV Board

### [wt32-ai-assistant](./wt32-ai-assistant) — WT32 AI Assistant Firmware

ESP32-based AI assistant with an animated emoticon face, UART-MCP communication, and a **MCP Hub** that proxies tool calls to remote IoT devices over WiFi.

- WT32-SC01 + Ai-WV01-32S-Kit AI voice module
- 10 animated emotions via direct GFX rendering
- Local tools: screen brightness, LED switch
- MCP Hub: HTTP REST API + mDNS discovery, up to 16 remote devices
- Python tools for mDNS discovery and device simulation

## Architecture Overview

```
┌─────────────┐   UART (MCP)   ┌──────────────┐   HTTP (REST)   ┌──────────────┐
│  AI Module  │◄──────────────►│  ESP32 Hub   │◄───────────────►│ Remote IoT   │
│ (Ai-Thinker)│                │ (WT32-SC01)  │                 │ Devices      │
└─────────────┘                └──────────────┘                 └──────────────┘
                                      │
                               ┌──────┴──────┐
                               │ emMCP /     │
                               │ emMCP-arduino│
                               │ (protocol)  │
                               └─────────────┘
                                      │
                               ┌──────┴──────┐
                               │esp_emote_gfx│
                               │ (display)   │
                               └─────────────┘
```

## Quick Start

Each sub-project has its own build system and documentation. See the README in each directory for details.

1. **emMCP** — CMake: `mkdir build && cd build && cmake .. && make`
2. **emMCP-arduino** — Install as an Arduino/PlatformIO library
3. **esp_emote_gfx** — ESP-IDF component, add via `idf_component.yml`
4. **wt32-ai-assistant** — PlatformIO: `pio run -e wt32-sc01`

## License

- **emMCP**, **emMCP-arduino**, **wt32-ai-assistant** — MIT License (Copyright 2025 Ai-Thinker)
- **esp_emote_gfx** — Apache License 2.0 (Copyright Espressif Systems)
