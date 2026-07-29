# emMCP - Arduino Library

Arduino port of [emMCP](https://github.com/Ai-Thinker-Open/emMCP) (Easy MCU MCP) — an Ai-Thinker library for MCU-to-AI-module MCP communication via UART.

## Features

- Fluent builder API for defining MCP tools
- Supports multiple Serial ports (Serial, Serial1, Serial2, etc.)
- Event-driven callback system for AI module status
- Minimal resource usage (RAM: ~62 bytes core, Flash: ~1.7KB core)
- Works on ESP32, STM32 Arduino core, AVR, SAMD and more

## Installation

### Arduino IDE

1. Download or clone this repository into your `Arduino/libraries/` folder
2. Restart Arduino IDE

### PlatformIO

Add to `lib_deps` in `platformio.ini`:

```ini
lib_deps =
    emMCP
```

## Quick Start

```cpp
#include <emMCP.h>

EmMCP mcp(Serial1);  // Serial port connected to AI module

const int LED_PIN = 2;

void ledSetHandler(cJSON* params) {
    bool enable = EmMCP::getParamBool(params, "enable");
    digitalWrite(LED_PIN, enable ? HIGH : LOW);
    EmMCP::respondOk();
}

void ledCheckHandler(cJSON* params) {
    bool state = digitalRead(LED_PIN) == HIGH;
    EmMCP::respond(state ? "true" : "false");
}

void setup() {
    Serial.begin(115200);      // Debug output
    Serial1.begin(115200);     // AI module UART

    pinMode(LED_PIN, OUTPUT);

    mcp.begin();
    mcp.addTool("LED", "Control the onboard LED")
       .addProperty("enable", "true=on, false=off", EmMCPPropType::Boolean)
       .onSet(ledSetHandler)
       .onCheck(ledCheckHandler);
    mcp.registerTools();
    mcp.wakeUp(20);
}

void loop() {
    mcp.loop();
}
```

## API Reference

### Setup

| Method | Description |
|--------|-------------|
| `EmMCP(Stream& serial, uint16_t rxBufferSize = 256)` | Constructor. Pass the Serial connected to AI module |
| `bool begin()` | Initialize the MCP subsystem. Call in `setup()` |

### Tool Definition (Fluent Builder)

| Method | Description |
|--------|-------------|
| `addTool(name, description)` | Start defining a tool. Returns `*this` for chaining |
| `addProperty(name, description, type)` | Add a property to the current tool |
| `onSet(callback)` | Set callback for AI commands (write/control) |
| `onCheck(callback)` | Set callback for AI queries (read/status) |
| `registerTools()` | Register all defined tools with the AI module |

### Main Loop

| Method | Description |
|--------|-------------|
| `loop(int tickDelayMs = 10)` | Call in `loop()`. Processes Serial input and MCP events |

### AI Module Control

| Method | Description |
|--------|-------------|
| `setBaudrate(baudrate)` | Set UART baudrate |
| `wakeUp(duration)` | Wake AI module for `duration` seconds |
| `setVolume(volume)` | Set AI speaker volume (0-100) |
| `checkVolume()` | Query current AI volume |

### Response Helpers

| Method | Description |
|--------|-------------|
| `respond(value)` | Send a response string |
| `respondOk()` | Send success response (`"true"`) |
| `respondError()` | Send failure response (`"false"`) |

### Parameter Helpers

| Method | Description |
|--------|-------------|
| `getParam(params, name)` | Get cJSON parameter by name |
| `getParamBool(params, name)` | Get boolean parameter |
| `getParamInt(params, name)` | Get integer parameter |
| `getParamString(params, name)` | Get string parameter |

### Events

| Event | Description |
|-------|-------------|
| `EmMCPEvent_AiStart` | AI module started |
| `EmMCPEvent_AiWake` | AI module woke up |
| `EmMCPEvent_AiSleep` | AI module went to sleep |
| `EmMCPEvent_AiWifiConnected` | WiFi connected |
| `EmMCPEvent_AiWifiGotIP` | Got IP address |
| `EmMCPEvent_AiMcpCmd` | MCP command received |
| `EmMCPEvent_AiMcpText` | MCP text received |
| `EmMCPEvent_AiMcpCheck` | MCP check command |

### Property Types

| Type | Description |
|------|-------------|
| `EmMCPPropType_Boolean` | JSON boolean |
| `EmMCPPropType_Number` | JSON number |
| `EmMCPPropType_String` | JSON string |
| `EmMCPPropType_Array` | JSON array |
| `EmMCPPropType_Object` | JSON object |

## Configuration

### Debug Logging

By default, debug log output goes to `Serial` at 115200 baud. To disable:

```cpp
// Before including emMCP.h
#define EMMCP_DEBUG_SERIAL  Serial  // Change debug output port
// Or to disable:
// #define EMMCP_NO_DEBUG
```

### ANSI Colors

If your terminal supports ANSI colors (e.g., when using PlatformIO Serial Monitor):

```cpp
#define EMMCP_ANSI_COLORS
```

### Tool Limits

Default limits match the original C library. Override before including:

```cpp
#define EMMCP_MAX_TOOLS 5
#define EMMCP_MAX_PROPERTIES 8
```

## Wiring

Connect the AI module's UART to your Arduino:

| AI Module | Arduino |
|-----------|---------|
| TX | RX (Serial1 or chosen port) |
| RX | TX (Serial1 or chosen port) |
| GND | GND |

Use level shifters if the AI module uses 3.3V logic and your Arduino is 5V.

## License

MIT License - see [LICENSE](LICENSE) for details.

Original emMCP library by [Ai-Thinker](https://www.ai-thinker.com/).
