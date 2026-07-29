# WT32 AI Assistant 架构流程

## 概述

WT32-SC01 (ESP32-WROVER-B) + Ai-WV01-32S-Kit AI助手固件。通过 UART-MCP 协议与外部AI模块通信，显示动画表情脸，暴露硬件控制（屏幕亮度、LED）为MCP工具。同时作为 LAN 内的 MCP Hub，将其他设备的工具转发给 AI 模块。

## 架构图

```
┌─────────────────────────────────────────────────────────┐
│                   AI Module (外部模块)                      │
└──────────────┬──────────────────────────────┬────────────┘
               │ UART (Serial1, TX=4, RX=27)  │
               ▼                              │
┌──────────────────────┐                       │
│   EmMCP (mcp)        │                       │
│   UART协议解析        │                       │
└──────┬───────────────┘                       │
       │                                       │
       ├─ 事件回调 → onAiEvent()               │
       │   ┌─────────────────────────────┐     │
       │   │  mcp_tools.cpp              │     │
       │   │  • 更新 ai_state/ai_emotion │     │
       │   │  • 更新 ai_text             │     │
       │   │  • emote_gfx_show()  ───────┼──┐  │
       │   │  • ui_request_update()      │  │  │
       │   └─────────────────────────────┘  │  │
       │                                    │  │
       ├─ 工具回调 → screen.brightness      │  │
       │   → ledcWrite() 控制背光            │  │
       │                                    │  │
       ├─ 工具回调 → led.switch              │  │
       │   → digitalWrite() 控制LED          │  │
       │                                    │  │
       └─ 工具回调 → remote.call (代理)      │  │
           → mcp_proxy_enqueue() 入队       │  │
                                            │  │
┌────────────────────────────────────────────┼──┼─┐
│  main.cpp loop()                           │  │ │
│                                            │  │ │
│  ① mcp.loop(5)      ─ 解析UART消息         │  │ │
│  ② 设备变更检测 → resetTools+重注册         │  │ │
│  ③ mcp_proxy_loop()  ─ 处理代理队列         │  │ │
│  ④ ui_update_loop() ─ 刷新LVGL控件  ◄──────┘  │ │
│  ⑤ lv_timer_handler()─ LVGL渲染              │ │
│  ⑥ emote_gfx_cycle_tick()─ 动画帧   ◄────────┘ │
│  ⑦ delay(5)                                  │
└──────────────────────────────────────────────┘

┌──────────────┐  ┌──────────────┐  ┌──────────────┐
│  emote_gfx   │  │    ui.cpp    │  │  lgfx_setup  │
│  离屏帧缓冲   │  │  LVGL UI控件  │  │  显示+触控配置 │
│  120x120     │  │  状态栏/文字区 │  │  ST7796S+FT5x06│
│  pushImage   │  │  亮度滑块     │  │  40MHz SPI    │
└──────────────┘  └──────────────┘  └──────────────┘

┌─────────────────────────────────────────────────────┐
│               MCP Proxy 数据流                       │
└─────────────────────────────────────────────────────┘

  局域网设备                  WT32 (Hub)                AI 模块
      │                         │                        │
      │  POST /api/mcp          │                        │
      │  (注册设备+工具)         │                        │
      ├────────────────────────►│                        │
      │                         │ trigger_reregister     │
      │                         │ resetTools()+          │
      │                         │ registerTools()        │
      │                         ├───────────────────────►│ mcp-tool
      │                         │ (含 remote.call 工具)  │ (工具列表)
      │                         │                        │
      │                         │ mcp_set remote.call    │
      │                         │◄───────────────────────┤ (AI调用)
      │                         │ enqueue                │
      │                         │                        │
      │  POST <mcp_endpoint>    │                        │
      │  {tool, params}         │                        │
      │◄────────────────────────┤                        │
      │                         │                        │
      │  200 OK                 │                        │
      │  {result: ...}          │                        │
      ├────────────────────────►│                        │
      │                         │ mcp-responsive         │
      │                         ├───────────────────────►│ (结果回传)
      │                         │                        │
```

## 模块职责

| 模块 | 职责 | 关键接口 |
|------|------|---------|
| **main.cpp** | 入口、硬件初始化、主循环编排 | `setup()`, `loop()` |
| **mcp_tools** | 共享状态、本地MCP工具、AI事件分发 | `ai_state`, `ai_emotion`, `ai_text`, `onAiEvent()`, `register_mcp_tools()` |
| **mcp_proxy** | 远程设备MCP工具代理转发 | `mcp_proxy_init()`, `mcp_proxy_register_tool()`, `mcp_proxy_loop()`, `mcp_proxy_enqueue()` |
| **wifi_hub** | WiFi+HTTP Hub，设备注册管理 | `wifi_hub_init()`, `wifi_hub_loop()`, `wifi_hub_get_device()` |
| **emote_gfx** | 表情脸动画（离屏帧缓冲，无闪烁） | `emote_gfx_init()`, `emote_gfx_show()`, `emote_gfx_cycle_tick()` |
| **ui** | LVGL UI（状态栏、文字区、亮度滑块） | `ui_init()`, `ui_request_update()`, `ui_update_loop()` |
| **lgfx_setup** | 显示+触控硬件配置 | `extern LGFX lcd` |
| **emMCP** | UART-MCP协议库（外部） | `mcp.loop()`, `mcp.begin()`, `mcp.registerTools()`, `mcp.resetTools()` |

## 数据流

1. **AI模块** 通过 UART 发送 JSON 消息
2. **EmMCP** 解析后回调 `onAiEvent()` 或工具回调
3. **mcp_tools** 更新共享状态（`ai_state`/`ai_emotion`/`ai_text`），调用 `emote_gfx_show()` 切表情、`ui_request_update()` 标记 UI 需刷新
4. **主循环** 依次执行：处理UART → 设备变更重注册 → 处理代理队列 → 刷新LVGL → LVGL渲染 → 表情动画帧 → 延时
5. **emote_gfx** 在离屏缓冲画完整帧，一次性 `pushImage` 到屏幕（在 LVGL 渲染之后，避免被覆盖）

## MCP Proxy 协议

### 远程设备注册

设备通过 HTTP POST `/api/mcp` 注册到 Hub：
```json
{
  "name": "my-pc",
  "mcp_endpoint": "http://192.168.1.10:3000/mcp",
  "tools": ["led.switch", "screen.brightness"],
  "description": "My PC MCP server"
}
```

注册成功后，WT32 会触发工具重注册，向 AI 模块发送包含 `remote.call` 的新工具列表。`remote.call` 的 description 动态列出所有可用设备及其工具。

### AI 模块调用远程工具

AI 模块通过 UART 发送：
```
mcp_set {"role":"AI board","msgType":"mcp_set","tools":"remote.call","data":{"device":"my-pc","tool":"led.switch","params":"{\"enable\":true}"}}
```

WT32 的 `remote.call` 回调将请求入队，主循环中 `mcp_proxy_loop()` 处理队列，向设备 `mcp_endpoint` 发起 HTTP POST：
```json
{"tool":"led.switch","params":{"enable":true}}
```

设备响应：
```json
{"status":"ok","result":true}
```

WT32 通过 UART 将结果回传 AI 模块：
```
mcp-responsive {"role":"MCU","msgType":"status","data":{"status":"ok","result":true}}
```

### 错误处理

| 场景 | 响应 |
|------|------|
| 设备未找到 | `{"error":"device '...' not found"}` |
| 缺少参数 | `{"error":"missing device or tool parameter"}` |
| 队列满 | `{"error":"proxy busy"}` |
| HTTP 失败/超时 | `{"error":"HTTP failed: <code>"}` |

## 表情动画

- 10种表情（NORMAL/HAPPY/SAD/ANGRY/COOL/SURPRISED/PLAYFUL/LOVING/MUSIC/SLEEPY），每个有独立帧动画
- 默认每10秒自动轮换，AI事件触发时立刻切换并冷却3秒后恢复轮换
- 离屏帧缓冲（120x120 RGB565, PSRAM）+ `pushImage` 确保无闪烁

| 表情 | 动画效果 |
|------|---------|
| NORMAL | 微笑 + 眨眼 |
| HAPPY | 笑嘴上下弹动 + 眨眼 |
| SAD | 泪珠周期掉落 + 眨眼 |
| ANGRY | 眉毛抽搐 + 嘴巴抖动 + 眨眼 |
| COOL | 墨镜反光 + 微笑 + 眨眼 |
| SURPRISED | 眼睛脉冲放大缩小 + O嘴变化 |
| PLAYFUL | 左眼单眨 + 吐舌头 + 眨眼 |
| LOVING | 心形眼脉冲 + 亲吻嘴动作 |
| MUSIC | 眼睛左右摇摆 + 嘴巴张合 |
| SLEEPY | 眯眼 + 周期哈欠 + Z字浮动 |

## 硬件引脚

| 功能 | GPIO |
|------|------|
| SPI MOSI | 13 |
| SPI SCLK | 14 |
| SPI CS | 15 |
| SPI DC | 21 |
| SPI RST | 22 |
| Backlight (PWM) | 23 |
| I2C SDA (Touch) | 18 |
| I2C SCL (Touch) | 19 |
| Touch INT | 39 |
| AI UART TX | 4 |
| AI UART RX | 27 |
| LED | 33 |

## MCP 工具

| 工具名 | 参数 | 功能 |
|--------|------|------|
| screen.brightness | Number 0-100 | 控制屏幕背光亮度（本地） |
| led.switch | Boolean | 控制GPIO33 LED开关（本地） |
| remote.call | device/tool/params | 调用远程设备的MCP工具（代理） |

## AI 事件处理

| 事件 | 状态变化 | 表情 |
|------|---------|------|
| AiWake | → LISTENING | HAPPY |
| AiSleep | → SLEEPING | SLEEPY |
| AiStart | → IDLE | NORMAL |
| AiMcpText (state=1) | → SPEAKING | 解析emotion字段 |
| AiMcpText (state=0) | → LISTENING | NORMAL |
| AiWifiConnected | — | — |
| AiWifiDisconnect | — | — |



