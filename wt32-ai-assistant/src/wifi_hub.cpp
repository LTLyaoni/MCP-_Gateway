/*
 * wifi_hub.cpp — WiFi HTTP Hub实现
 *
 * 核心功能：
 *   1. WiFi STA模式连接路由器，指数退避重连(1s→2s→4s→...→30s)
 *   2. mDNS广播 _mcp-hub._tcp 服务，供局域网设备自动发现
 *   3. HTTP REST API:
 *      POST   /api/mcp    — 注册/更新设备（name去重，同name覆盖）
 *      GET    /api/mcp    — 查询所有已注册设备
 *      DELETE /api/mcp?name=xxx — 删除设备
 *      GET    /api/health — 健康检查(IP/设备数/PSRAM)
 *   4. 设备增删时触发MCP工具重注册（通过mcp_proxy_trigger_reregister()）
 */

#include "wifi_hub.h"
#include "ui.h"
#include "mcp_proxy.h"
#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>

extern "C" {
#include "utility/cJSON.h"
}

static const char *kSsid     = nullptr;
static const char *kPassword = nullptr;

static bool        s_wifi_connected      = false;
static bool        s_wifi_initialized    = false;
static unsigned long s_last_connect_attempt = 0;
static int         s_retry_interval_ms   = 1000;
static char        s_ip_str[16]          = "";

static WebServer  s_server(WIFI_HUB_HTTP_PORT);
static McpDevice  s_devices[WIFI_HUB_MAX_DEVICES];
static int        s_device_count         = 0;

/* ---- helpers ---- */

static int find_device_by_name(const char *name) {
  for (int i = 0; i < WIFI_HUB_MAX_DEVICES; i++) {
    if (s_devices[i].active && strcmp(s_devices[i].name, name) == 0)
      return i;
  }
  return -1;
}

static int find_empty_slot() {
  for (int i = 0; i < WIFI_HUB_MAX_DEVICES; i++) {
    if (!s_devices[i].active)
      return i;
  }
  return -1;
}

static void store_str(char *dst, size_t len, const char *src) {
  if (!src) { dst[0] = '\0'; return; }
  strncpy(dst, src, len - 1);
  dst[len - 1] = '\0';
}

/* ---- WiFi events ---- */

static void on_wifi_event(WiFiEvent_t event) {
  switch (event) {
    case SYSTEM_EVENT_STA_GOT_IP:
      s_wifi_connected = true;
      s_retry_interval_ms = 1000;
      snprintf(s_ip_str, sizeof(s_ip_str), "%s",
               WiFi.localIP().toString().c_str());
      Serial.printf("[WiFiHub] Connected, IP: %s\n", s_ip_str);

      /* restart mDNS after getting IP */
      MDNS.end();
      if (MDNS.begin(WIFI_HUB_HOSTNAME)) {
        MDNS.addService("_mcp-hub", "_tcp", WIFI_HUB_HTTP_PORT);
        MDNS.addServiceTxt("_mcp-hub", "_tcp", "path", "/api/mcp");
        MDNS.addServiceTxt("_mcp-hub", "_tcp", "version", "1");
        Serial.println("[WiFiHub] mDNS started: " WIFI_HUB_HOSTNAME ".local");
      }
      ui_set_wifi_connected(true);
      break;

    case SYSTEM_EVENT_STA_DISCONNECTED:
      s_wifi_connected = false;
      s_ip_str[0] = '\0';
      Serial.println("[WiFiHub] Disconnected, will retry");
      ui_set_wifi_connected(false);
      break;

    default:
      break;
  }
}

/* ---- HTTP handlers ---- */

/*
 * POST /api/mcp — 注册或更新设备
 * Body: {"name":"my-pc","mcp_endpoint":"http://...","tools":["t1","t2"],"description":"..."}
 * name是去重key，相同name会覆盖原有记录（更新mcp_endpoint/tools等字段）。
 * 注册成功后触发MCP工具重注册，让AI模块看到最新的remote.call描述。
 */
static void handle_post_mcp() {
  String body = s_server.arg("plain");
  if (body.length() == 0) {
    s_server.send(400, "application/json",
                  "{\"status\":\"error\",\"message\":\"empty body\"}");
    return;
  }

  cJSON *root = cJSON_Parse(body.c_str());
  if (!root) {
    s_server.send(400, "application/json",
                  "{\"status\":\"error\",\"message\":\"invalid JSON\"}");
    return;
  }

  cJSON *name_item = cJSON_GetObjectItemCaseSensitive(root, "name");
  if (!name_item || !cJSON_IsString(name_item)) {
    cJSON_Delete(root);
    s_server.send(400, "application/json",
                  "{\"status\":\"error\",\"message\":\"missing 'name'\"}");
    return;
  }

  cJSON *endpoint_item = cJSON_GetObjectItemCaseSensitive(root, "mcp_endpoint");
  if (!endpoint_item || !cJSON_IsString(endpoint_item)) {
    cJSON_Delete(root);
    s_server.send(400, "application/json",
                  "{\"status\":\"error\",\"message\":\"missing 'mcp_endpoint'\"}");
    return;
  }

  const char *dev_name = name_item->valuestring;

  /* find slot: update existing or use empty */
  int slot = find_device_by_name(dev_name);
  if (slot < 0) {
    slot = find_empty_slot();
    if (slot < 0) {
      cJSON_Delete(root);
      s_server.send(507, "application/json",
                    "{\"status\":\"error\",\"message\":\"device limit reached\"}");
      return;
    }
  }

  McpDevice &dev = s_devices[slot];
  store_str(dev.name, sizeof(dev.name), dev_name);
  store_str(dev.mcp_endpoint, sizeof(dev.mcp_endpoint),
            endpoint_item->valuestring);

  cJSON *desc_item = cJSON_GetObjectItemCaseSensitive(root, "description");
  store_str(dev.description, sizeof(dev.description),
            desc_item ? desc_item->valuestring : nullptr);

  cJSON *tools_item = cJSON_GetObjectItemCaseSensitive(root, "tools");
  if (tools_item && cJSON_IsArray(tools_item)) {
    char *tools_str = cJSON_PrintUnformatted(tools_item);
    store_str(dev.tools_json, sizeof(dev.tools_json), tools_str);
    cJSON_free(tools_str);
  } else {
    dev.tools_json[0] = '\0';
  }

  dev.last_seen = millis();
  dev.active    = true;

  /* recount */
  s_device_count = 0;
  for (int i = 0; i < WIFI_HUB_MAX_DEVICES; i++)
    if (s_devices[i].active) s_device_count++;

  cJSON_Delete(root);

  char resp[128];
  snprintf(resp, sizeof(resp),
           "{\"status\":\"ok\",\"registered\":\"%s\"}", dev_name);
  s_server.send(200, "application/json", resp);

  Serial.printf("[WiFiHub] Registered device: %s -> %s (count=%d)\n",
                dev_name, dev.mcp_endpoint, s_device_count);

  /* Refresh device list on screen */
  ui_update_device_list();

  /*
   * 触发MCP工具重注册：remote.call的description需要包含最新设备列表，
   * 通知主循环执行 resetTools()+register_mcp_tools()+registerTools()
   */
  mcp_proxy_trigger_reregister();
}

/* GET /api/mcp — 查询所有已注册设备 */
static void handle_get_mcp() {
  cJSON *root = cJSON_CreateObject();
  cJSON *arr  = cJSON_CreateArray();

  for (int i = 0; i < WIFI_HUB_MAX_DEVICES; i++) {
    if (!s_devices[i].active) continue;
    cJSON *dev = cJSON_CreateObject();
    cJSON_AddStringToObject(dev, "name", s_devices[i].name);
    cJSON_AddStringToObject(dev, "mcp_endpoint", s_devices[i].mcp_endpoint);
    if (s_devices[i].description[0])
      cJSON_AddStringToObject(dev, "description", s_devices[i].description);
    if (s_devices[i].tools_json[0]) {
      cJSON *tools = cJSON_Parse(s_devices[i].tools_json);
      if (tools) cJSON_AddItemToObject(dev, "tools", tools);
    }
    cJSON_AddNumberToObject(dev, "last_seen", s_devices[i].last_seen);
    cJSON_AddItemToArray(arr, dev);
  }

  cJSON_AddItemToObject(root, "devices", arr);
  char *resp = cJSON_PrintUnformatted(root);
  s_server.send(200, "application/json", resp);
  cJSON_free(resp);
  cJSON_Delete(root);
}

/* DELETE /api/mcp?name=xxx — 删除指定设备，触发工具重注册 */
static void handle_delete_mcp() {
  if (!s_server.hasArg("name")) {
    s_server.send(400, "application/json",
                  "{\"status\":\"error\",\"message\":\"missing 'name' param\"}");
    return;
  }
  String name = s_server.arg("name");
  int slot = find_device_by_name(name.c_str());
  if (slot < 0) {
    s_server.send(404, "application/json",
                  "{\"status\":\"error\",\"message\":\"device not found\"}");
    return;
  }
  s_devices[slot].active = false;
  s_device_count = 0;
  for (int i = 0; i < WIFI_HUB_MAX_DEVICES; i++)
    if (s_devices[i].active) s_device_count++;

  char resp[128];
  snprintf(resp, sizeof(resp),
           "{\"status\":\"ok\",\"removed\":\"%s\"}", name.c_str());
  s_server.send(200, "application/json", resp);

  /* Refresh device list on screen */
  ui_update_device_list();

  /* 同注册：删除设备后也需重注册，让AI模块的工具列表移除该设备 */
  mcp_proxy_trigger_reregister();
}

/* GET /api/health — 健康检查：WiFi状态、IP、设备数、可用PSRAM */
static void handle_health() {
  cJSON *root = cJSON_CreateObject();
  cJSON_AddStringToObject(root, "status", "ok");
  cJSON_AddBoolToObject(root, "wifi", s_wifi_connected);
  cJSON_AddStringToObject(root, "ip",
                          s_wifi_connected ? s_ip_str : "0.0.0.0");
  cJSON_AddNumberToObject(root, "devices", s_device_count);
  cJSON_AddNumberToObject(root, "free_psram",
                          (double)ESP.getFreePsram());
  char *resp = cJSON_PrintUnformatted(root);
  s_server.send(200, "application/json", resp);
  cJSON_free(resp);
  cJSON_Delete(root);
}

/* ---- public API ---- */

void wifi_hub_init(const char *ssid, const char *password) {
  kSsid     = ssid;
  kPassword = password;

  memset(s_devices, 0, sizeof(s_devices));

  WiFi.mode(WIFI_STA);
  WiFi.setHostname(WIFI_HUB_HOSTNAME);
  WiFi.onEvent(on_wifi_event);
  WiFi.begin(kSsid, kPassword);

  Serial.printf("[WiFiHub] Connecting to %s ...\n", kSsid);

  /* HTTP routes */
  s_server.on("/api/mcp",    HTTP_POST,   handle_post_mcp);
  s_server.on("/api/mcp",    HTTP_GET,    handle_get_mcp);
  s_server.on("/api/mcp",    HTTP_DELETE, handle_delete_mcp);
  s_server.on("/api/health", HTTP_GET,    handle_health);
  s_server.begin();

  Serial.println("[WiFiHub] HTTP server started on port 8080");
  s_wifi_initialized = true;
}

void wifi_hub_loop() {
  if (!s_wifi_initialized) return;

  /* WiFi reconnect with exponential backoff (1s→2s→4s→...→30s max) */
  if (!s_wifi_connected &&
      millis() - s_last_connect_attempt > (unsigned long)s_retry_interval_ms) {
    Serial.println("[WiFiHub] Retrying WiFi connection...");
    WiFi.begin(kSsid, kPassword);
    s_last_connect_attempt = millis();
    s_retry_interval_ms = min(s_retry_interval_ms * 2, 30000);
  }

  s_server.handleClient();
}

int wifi_hub_device_count() {
  return s_device_count;
}

const McpDevice *wifi_hub_get_device(int index) {
  int count = 0;
  for (int i = 0; i < WIFI_HUB_MAX_DEVICES; i++) {
    if (!s_devices[i].active) continue;
    if (count == index) return &s_devices[i];
    count++;
  }
  return nullptr;
}

bool wifi_hub_is_connected() {
  return s_wifi_connected;
}

const char *wifi_hub_get_ip() {
  return s_wifi_connected ? s_ip_str : "0.0.0.0";
}
