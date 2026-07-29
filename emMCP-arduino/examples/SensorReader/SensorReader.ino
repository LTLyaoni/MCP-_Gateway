/*
 * emMCP Sensor Reader Example
 *
 * Demonstrates a multi-property MCP tool for reading sensor data
 * (simulated temperature and humidity) via the AI-Thinker UART-MCP protocol.
 *
 * Wiring:
 *   AI Module TX -> Arduino RX (Serial1)
 *   AI Module RX -> Arduino TX (Serial1)
 *   AI Module GND -> Arduino GND
 *
 * Compatible with: ESP32, STM32 Arduino, and boards with multiple Serial ports.
 */

#include <emMCP.h>

EmMCP mcp(Serial1);

/* Simulated sensor values */
float temperature = 25.0f;
float humidity = 60.0f;

void sensorSetHandler(cJSON* params) {
  /* AI is setting calibration or threshold values */
  cJSON* temp = EmMCP::getParam(params, "temperature");
  cJSON* hum = EmMCP::getParam(params, "humidity");

  if (temp && cJSON_IsNumber(temp)) {
    temperature = (float)temp->valuedouble;
    Serial.print("Temperature set to: ");
    Serial.println(temperature);
  }
  if (hum && cJSON_IsNumber(hum)) {
    humidity = (float)hum->valuedouble;
    Serial.print("Humidity set to: ");
    Serial.println(humidity);
  }
  EmMCP::respondOk();
}

void sensorCheckHandler(cJSON* params) {
  /* AI is querying current sensor readings */
  char response[64];
  snprintf(response, sizeof(response),
           "{\"temperature\":%.1f,\"humidity\":%.1f}",
           temperature, humidity);
  Serial.print("Sensor check response: ");
  Serial.println(response);
  EmMCP::respond(response);
}

void onAiEvent(EmMCPEvent event, EmMCPPropType type, const char* data) {
  switch (event) {
    case EmMCPEvent_AiStart:
      Serial.println("[Event] AI module started, re-registering tools...");
      mcp.registerTools();
      break;
    case EmMCPEvent_AiWake:
      Serial.println("[Event] AI module woke up");
      break;
    case EmMCPEvent_AiWifiConnected:
      Serial.println("[Event] AI WiFi connected");
      break;
    default:
      break;
  }
}

void setup() {
  Serial.begin(115200);       /* Debug output */
  Serial1.begin(115200);      /* AI module UART */

  mcp.begin();
  mcp.addTool("Sensor", "Read temperature and humidity sensor")
     .addProperty("temperature", "Current temperature in Celsius, query sends null", EmMCPPropType_Number)
     .addProperty("humidity", "Current humidity percentage, query sends null", EmMCPPropType_Number)
     .onSet(sensorSetHandler)
     .onCheck(sensorCheckHandler);
  mcp.registerTools();

  mcp.onEvent(onAiEvent);
  mcp.wakeUp(30);

  Serial.println("emMCP Sensor example ready");
}

void loop() {
  mcp.loop();

  /* Simulate slow sensor drift */
  static unsigned long lastUpdate = 0;
  if (millis() - lastUpdate > 5000) {
    temperature += (random(-10, 10) / 10.0f);
    humidity += (random(-5, 5) / 10.0f);
    temperature = constrain(temperature, 10.0f, 40.0f);
    humidity = constrain(humidity, 20.0f, 90.0f);
    lastUpdate = millis();
  }
}
