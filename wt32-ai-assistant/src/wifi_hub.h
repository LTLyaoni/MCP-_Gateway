#pragma once

#include <Arduino.h>

/*
 * wifi_hub.h — WiFi HTTP Hub（MCP设备注册中心）
 *
 * ESP32作为局域网内的MCP设备Hub：
 *   - WiFi STA模式连接路由器
 *   - HTTP REST API (端口8080) 提供设备注册/查询/删除
 *   - mDNS广播 _mcp-hub._tcp 服务，供设备自动发现
 *
 * 注意：ESP32的WiFi与AI模块(Ai-WV01-32S-Kit)的WiFi是独立的，
 *       AI模块有自己的WiFi连接，不经过ESP32。
 */

#define WIFI_HUB_MAX_DEVICES 16  /* 最多注册16个远程设备 */
#define WIFI_HUB_HTTP_PORT   8080
#define WIFI_HUB_HOSTNAME    "wt32-ai"  /* mDNS主机名: wt32-ai.local */

/*
 * McpDevice — 已注册远程设备的信息
 * name: 设备名（唯一标识，用于去重和代理路由）
 * mcp_endpoint: 设备的MCP服务HTTP地址（代理转发目标）
 * tools_json: 设备暴露的工具名列表(JSON数组字符串)
 * description: 设备描述
 * last_seen: 最后注册/更新时间(millis())
 * active: 槽位是否占用
 */
struct McpDevice {
  char name[32];
  char mcp_endpoint[128];
  char description[64];
  char tools_json[256];
  unsigned long last_seen;
  bool active;
};

void wifi_hub_init(const char *ssid, const char *password);
void wifi_hub_loop();                   /* 主循环：WiFi重连 +4指数退避 + HTTP服务 */
int  wifi_hub_device_count();           /* 已注册活跃设备数 */
const McpDevice *wifi_hub_get_device(int index); /* 按序号获取设备(0~count-1) */
bool wifi_hub_is_connected();           /* WiFi是否已连接 */
const char *wifi_hub_get_ip();          /* 获取本机IP字符串，未连接返回"0.0.0.0" */
