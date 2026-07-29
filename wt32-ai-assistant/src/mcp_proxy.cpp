/*
 * mcp_proxy.cpp — 远程设备MCP工具代理实现
 *
 * 核心职责：将AI模块对远程设备工具的调用，通过HTTP转发到目标设备的mcp_endpoint，
 * 并将响应回传给AI模块。
 *
 * 为什么用队列+主循环而不是在回调中直接HTTP？
 *   emMCP工具回调在 mcp.loop() 内部执行，如果阻塞做HTTP请求(1-3秒)，
 *   会卡死UART接收、LVGL渲染和整个主循环。所以回调只入队，主循环中异步处理。
 */

#include "mcp_proxy.h"
#include "wifi_hub.h"
#include <emMCP.h>
#include <HTTPClient.h>

extern "C" {
#include "utility/cJSON.h"
}

extern EmMCP mcp;

/* ---- Helpers ---- */

static void store_str(char *dst, size_t len, const char *src) {
  if (!src) { dst[0] = '\0'; return; }
  strncpy(dst, src, len - 1);
  dst[len - 1] = '\0';
}

/* ---- State ---- */

static ProxyRequest s_queue[MCP_PROXY_QUEUE_SIZE];
static char *s_resp_buf   = nullptr;  /* PSRAM: HTTP响应缓冲，避免栈溢出 */
static char *s_desc_buf   = nullptr;  /* PSRAM: remote.call描述缓冲，设备变更时重建 */
static bool  s_needs_rereg = false;   /* 设备增删时置true，主循环检测后重注册 */

/*
 * 构建remote.call的description字符串。
 * emMCP的addTool()只存char*指针不拷贝内容，所以用PSRAM静态缓冲区，
 * 更新缓冲区内容后再重注册即可让AI模块看到最新的设备+工具列表。
 *
 * 格式示例:
 *   "Call remote MCP device tools. Devices: 电脑(qq.switch:{enable:bool},led.switch:{enable:bool}), smart-light(set_color:{color:str,brightness:num})"
 * AI模块根据此描述生成正确的device/tool/params参数。
 */
void mcp_proxy_build_description() {
  if (!s_desc_buf) return;

  int pos = snprintf(s_desc_buf, MCP_PROXY_DESC_BUF_SIZE,
      "Call remote MCP device tools. Devices: ");

  int count = wifi_hub_device_count();
  bool first = true;
  for (int i = 0; i < count && pos < MCP_PROXY_DESC_BUF_SIZE - 2; i++) {
    const McpDevice *dev = wifi_hub_get_device(i);
    if (!dev) continue;

    if (!first) pos += snprintf(s_desc_buf + pos, MCP_PROXY_DESC_BUF_SIZE - pos, ", ");
    first = false;

    pos += snprintf(s_desc_buf + pos, MCP_PROXY_DESC_BUF_SIZE - pos, "%s(", dev->name);

    /* 解析tools_json，支持两种格式：
     *   简单格式: ["tool1","tool2"]  — 只有工具名
     *   详细格式: [{"name":"tool1","params":"{enable:bool}"}, ...]  — 带参数描述
     */
    if (dev->tools_json[0]) {
      cJSON *tools = cJSON_Parse(dev->tools_json);
      if (tools && cJSON_IsArray(tools)) {
        int arrSize = cJSON_GetArraySize(tools);
        for (int j = 0; j < arrSize && pos < MCP_PROXY_DESC_BUF_SIZE - 2; j++) {
          cJSON *item = cJSON_GetArrayItem(tools, j);
          if (j > 0) pos += snprintf(s_desc_buf + pos, MCP_PROXY_DESC_BUF_SIZE - pos, ",");

          if (cJSON_IsString(item)) {
            /* 简单格式：只有工具名 */
            pos += snprintf(s_desc_buf + pos, MCP_PROXY_DESC_BUF_SIZE - pos, "%s", item->valuestring);
          } else if (cJSON_IsObject(item)) {
            /* 详细格式：{name, params} */
            cJSON *tname = cJSON_GetObjectItemCaseSensitive(item, "name");
            cJSON *tparms = cJSON_GetObjectItemCaseSensitive(item, "params");
            if (tname && cJSON_IsString(tname)) {
              pos += snprintf(s_desc_buf + pos, MCP_PROXY_DESC_BUF_SIZE - pos, "%s", tname->valuestring);
              if (tparms && cJSON_IsString(tparms)) {
                pos += snprintf(s_desc_buf + pos, MCP_PROXY_DESC_BUF_SIZE - pos, ":%s", tparms->valuestring);
              }
            }
          }
        }
      }
      if (tools) cJSON_Delete(tools);
    }

    pos += snprintf(s_desc_buf + pos, MCP_PROXY_DESC_BUF_SIZE - pos, ")");
  }
}

/* ---- Init ---- */

void mcp_proxy_init() {
  memset(s_queue, 0, sizeof(s_queue));

  /* 用PSRAM而非栈/堆，ESP32-WROVER-B有8MB PSRAM，避免内部RAM压力 */
  s_resp_buf = (char *)ps_malloc(MCP_PROXY_RESP_BUF_SIZE);
  if (s_resp_buf) memset(s_resp_buf, 0, MCP_PROXY_RESP_BUF_SIZE);

  s_desc_buf = (char *)ps_malloc(MCP_PROXY_DESC_BUF_SIZE);
  if (s_desc_buf) memset(s_desc_buf, 0, MCP_PROXY_DESC_BUF_SIZE);

  mcp_proxy_build_description();
  Serial.println("[McpProxy] Initialized");
}

/* ---- Proxy tool callbacks ---- */

/*
 * remote.call的set/check回调。
 * AI模块无论发mcp_set还是mcp_check都走同一个处理流程：
 * 验证参数 → 查找设备 → 入队 → 等主循环HTTP转发。
 * 队列满或设备不存在时必须立即respond()，否则AI模块会一直等响应。
 */
/*
 * 从cJSON参数中提取字符串值。
 * emMCP协议中AI模块可能以数组格式传参: "device":["电脑"] 而非 "device":"电脑"
 * 需要兼容两种格式：字符串直接返回，数组取第一个元素。
 */
static const char *extract_param_string(cJSON *params, const char *name) {
  cJSON *item = cJSON_GetObjectItemCaseSensitive(params, name);
  if (!item) return nullptr;
  if (cJSON_IsString(item)) return item->valuestring;
  if (cJSON_IsArray(item)) {
    cJSON *first = cJSON_GetArrayItem(item, 0);
    if (first && cJSON_IsString(first)) return first->valuestring;
  }
  return nullptr;
}

/*
 * 从cJSON参数中提取params字段，序列化为JSON字符串。
 * emMCP传参格式: "params":["{\"enable\":true}"] 或 "params":[{"enable":true}]
 * 需要兼容：
 *   - 字符串: 直接返回
 *   - 字符串数组: 取第一个元素
 *   - 对象数组: 取第一个对象，序列化为JSON字符串（写入s_params_buf）
 *   - 对象: 直接序列化
 */
static char s_params_buf[256];

static const char *extract_params_json(cJSON *params, const char *name) {
  cJSON *item = cJSON_GetObjectItemCaseSensitive(params, name);
  if (!item) return "{}";

  /* 字符串直接返回 */
  if (cJSON_IsString(item)) return item->valuestring;

  /* 对象直接序列化 */
  if (cJSON_IsObject(item)) {
    char *s = cJSON_PrintUnformatted(item);
    if (s) {
      strncpy(s_params_buf, s, sizeof(s_params_buf) - 1);
      s_params_buf[sizeof(s_params_buf) - 1] = '\0';
      cJSON_free(s);
      return s_params_buf;
    }
    return "{}";
  }

  /* 数组：取第一个元素 */
  if (cJSON_IsArray(item)) {
    cJSON *first = cJSON_GetArrayItem(item, 0);
    if (!first) return "{}";
    if (cJSON_IsString(first)) return first->valuestring;
    if (cJSON_IsObject(first)) {
      char *s = cJSON_PrintUnformatted(first);
      if (s) {
        strncpy(s_params_buf, s, sizeof(s_params_buf) - 1);
        s_params_buf[sizeof(s_params_buf) - 1] = '\0';
        cJSON_free(s);
        return s_params_buf;
      }
    }
  }

  return "{}";
}

static void remoteCallSetHandler(cJSON *params) {
  const char *device = extract_param_string(params, "device");
  const char *tool   = extract_param_string(params, "tool");
  const char *pstr   = extract_params_json(params, "params");

  if (!device || !tool) {
    EmMCP::respond("{\"error\":\"missing device or tool parameter\"}");
    return;
  }

  /* 在Hub设备注册表中查找，确认设备存在 */
  int dev_count = wifi_hub_device_count();
  bool found = false;
  for (int i = 0; i < dev_count; i++) {
    const McpDevice *dev = wifi_hub_get_device(i);
    if (dev && strcmp(dev->name, device) == 0) { found = true; break; }
  }

  if (!found) {
    char err[64];
    snprintf(err, sizeof(err), "{\"error\":\"device '%s' not found\"}", device);
    EmMCP::respond(err);
    return;
  }

  if (!mcp_proxy_enqueue(device, tool, pstr ? pstr : "{}", false)) {
    EmMCP::respond("{\"error\":\"proxy busy\"}");
  }
}

static void remoteCallCheckHandler(cJSON *params) {
  remoteCallSetHandler(params);
}

/*
 * 注册remote.call代理工具。
 * description指针指向PSRAM静态缓冲区，设备增删时只需更新缓冲内容再重注册。
 */
void mcp_proxy_register_tool() {
  mcp_proxy_build_description();
  mcp.addTool("remote.call", s_desc_buf ? s_desc_buf : "Call tools on remote MCP devices")
     .addProperty("device", "Remote device name", EmMCPPropType_String)
     .addProperty("tool", "Tool name on the remote device", EmMCPPropType_String)
     .addProperty("params", "JSON object of tool parameters", EmMCPPropType_String)
     .onSet(remoteCallSetHandler)
     .onCheck(remoteCallCheckHandler);
}

/* ---- Queue ---- */

bool mcp_proxy_enqueue(const char *device, const char *tool,
                       const char *params, bool is_check) {
  for (int i = 0; i < MCP_PROXY_QUEUE_SIZE; i++) {
    if (!s_queue[i].active) {
      store_str(s_queue[i].device, sizeof(s_queue[i].device), device);
      store_str(s_queue[i].tool, sizeof(s_queue[i].tool), tool);
      store_str(s_queue[i].params, sizeof(s_queue[i].params), params);
      s_queue[i].is_check = is_check;
      s_queue[i].active   = true;
      Serial.printf("[McpProxy] Queued: %s.%s\n", device, tool);
      return true;
    }
  }
  return false;
}

/* ---- HTTP forwarding (main loop) ---- */

/* 根据设备名查找其mcp_endpoint URL */
static const char *find_device_endpoint(const char *name) {
  int count = wifi_hub_device_count();
  for (int i = 0; i < count; i++) {
    const McpDevice *dev = wifi_hub_get_device(i);
    if (dev && strcmp(dev->name, name) == 0)
      return dev->mcp_endpoint;
  }
  return nullptr;
}

/*
 * 主循环调用：从队列取一个请求，HTTP POST到目标设备，回传结果。
 * 每次只处理1个请求，避免长时间阻塞主循环。
 *
 * HTTP协议（WT32→远程设备）：
 *   POST <mcp_endpoint>
 *   Body: {"tool":"led.switch","params":{"enable":true}}
 *   Response: {"status":"ok","result":true} 或 {"status":"error","message":"..."}
 *
 * 收到响应后通过 EmMCP::respond() 发送 mcp-responsive UART消息回AI模块。
 */
void mcp_proxy_loop() {
  for (int i = 0; i < MCP_PROXY_QUEUE_SIZE; i++) {
    if (!s_queue[i].active) continue;

    ProxyRequest &req = s_queue[i];
    Serial.printf("[McpProxy] Forwarding: %s.%s params=%s\n",
                  req.device, req.tool, req.params);

    const char *endpoint = find_device_endpoint(req.device);
    if (!endpoint) {
      EmMCP::respond("{\"error\":\"device not found\"}");
      req.active = false;
      continue;
    }

    /* 构造转发JSON: {"tool":"xxx","params":{...}} */
    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "tool", req.tool);
    cJSON *params_json = cJSON_Parse(req.params);
    if (params_json) {
      cJSON_AddItemToObject(root, "params", params_json);
    } else {
      /* params不是合法JSON时作为原始字符串嵌入 */
      cJSON_AddRawToObject(root, "params", req.params);
    }
    char *body = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);

    /* HTTP POST到远程设备（阻塞，最长MCP_PROXY_HTTP_TIMEOUT_MS毫秒） */
    HTTPClient http;
    WiFiClient client;
    http.begin(client, endpoint);
    http.addHeader("Content-Type", "application/json");
    http.setTimeout(MCP_PROXY_HTTP_TIMEOUT_MS);

    int httpCode = http.POST(body);
    cJSON_free(body);

    if (httpCode > 0) {
      String response = http.getString();
      Serial.printf("[McpProxy] HTTP %d: %s\n", httpCode, response.c_str());

      /* 通过PSRAM缓冲区转发响应，避免String临时对象栈溢出 */
      if (s_resp_buf) {
        strncpy(s_resp_buf, response.c_str(), MCP_PROXY_RESP_BUF_SIZE - 1);
        s_resp_buf[MCP_PROXY_RESP_BUF_SIZE - 1] = '\0';
        EmMCP::respond(s_resp_buf);
      } else {
        EmMCP::respond(response.c_str());
      }
    } else {
      Serial.printf("[McpProxy] HTTP error: %d\n", httpCode);
      char err[48];
      snprintf(err, sizeof(err), "{\"error\":\"HTTP failed: %d\"}", httpCode);
      EmMCP::respond(err);
    }

    http.end();
    req.active = false;
    break; /* 每次循环只处理1个请求，尽快交还主循环 */
  }
}

/* ---- Re-registration trigger ---- */

/*
 * 设备增删时由wifi_hub调用，设置标志。
 * 主循环检测到标志后执行: mcp.resetTools() → register_mcp_tools() → mcp.registerTools()
 * 这样AI模块收到最新的工具列表（remote.call的description包含最新设备+工具清单）。
 */
void mcp_proxy_trigger_reregister() {
  s_needs_rereg = true;
  Serial.println("[McpProxy] Re-registration triggered");
}

bool mcp_proxy_needs_reregister() {
  return s_needs_rereg;
}

void mcp_proxy_clear_reregister() {
  s_needs_rereg = false;
}
