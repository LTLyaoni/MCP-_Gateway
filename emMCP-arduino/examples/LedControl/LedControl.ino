/*
 * emMCP LED Control Example
 *
 * Demonstrates a simple MCP tool with a single boolean property
 * to control an LED via the AI-Thinker UART-MCP protocol.
 *
 * Wiring:
 *   AI Module TX -> Arduino RX (Serial1)
 *   AI Module RX -> Arduino TX (Serial1)
 *   AI Module GND -> Arduino GND
 *
 * Compatible with: ESP32, STM32 Arduino, and boards with multiple Serial ports.
 * For boards with only one Serial (e.g., Uno), use SoftwareSerial or
 * change Serial1 to Serial and remove debug output.
 */

#include <emMCP.h>

/* Use Serial1 to talk to the AI module.
 * On ESP32: Serial1 uses pins 9 (RX) and 10 (TX) by default.
 * On STM32 Arduino: Serial1 is typically PA10/PA9.
 * Adjust pins for your board as needed.
 */
EmMCP mcp(Serial1);

const int LED_PIN = 2;

void ledSetHandler(cJSON* params) {
  bool enable = EmMCP::getParamBool(params, "enable");
  digitalWrite(LED_PIN, enable ? HIGH : LOW);
  Serial.print("LED set: ");
  Serial.println(enable ? "ON" : "OFF");
  EmMCP::respondOk();
}

void ledCheckHandler(cJSON* params) {
  bool state = digitalRead(LED_PIN) == HIGH;
  Serial.print("LED check: ");
  Serial.println(state ? "ON" : "OFF");
  EmMCP::respond(state ? "true" : "false");
}

void onAiEvent(EmMCPEvent event, EmMCPPropType type, const char* data) {
  switch (event) {
    case EmMCPEvent_AiStart:
      Serial.println("[Event] AI module started");
      /* Re-register tools after AI module restart */
      mcp.registerTools();
      break;
    case EmMCPEvent_AiWake:
      Serial.println("[Event] AI module woke up");
      break;
    case EmMCPEvent_AiSleep:
      Serial.println("[Event] AI module went to sleep");
      break;
    case EmMCPEvent_AiWifiConnected:
      Serial.println("[Event] AI WiFi connected");
      break;
    case EmMCPEvent_AiMcpCmd:
      Serial.print("[Event] MCP command: ");
      Serial.println(data);
      break;
    default:
      break;
  }
}

void setup() {
  Serial.begin(115200);       /* Debug output */
  Serial1.begin(115200);      /* AI module UART */

  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);

  mcp.begin();
  mcp.addTool("LED", "Control the onboard LED")
     .addProperty("enable", "true=on, false=off, null=query", EmMCPPropType_Boolean)
     .onSet(ledSetHandler)
     .onCheck(ledCheckHandler);
  mcp.registerTools();

  mcp.onEvent(onAiEvent);
  mcp.setVolume(50);
  mcp.wakeUp(20);

  Serial.println("emMCP LED example ready");
}

void loop() {
  mcp.loop();
}
