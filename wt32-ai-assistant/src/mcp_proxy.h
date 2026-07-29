#pragma once

#include <Arduino.h>

/*
 * MCP Proxy — 远程设备MCP工具代理
 *
 * 设计原因：
 *   emMCP库最多注册5个工具，本地已用2个(screen.brightness, led.switch)，
 *   远程设备可能有大量工具，无法逐个注册。因此用1个"代理工具"remote.call
 *   统一代理所有远程设备工具调用，AI模块调用时传入 device+tool+params 三参数。
 *
 * 调用流程：
 *   1. AI模块通过UART发 mcp_set remote.call {device:"my-pc", tool:"led.switch", params:"..."}
 *   2. 回调入队请求后立即返回（不阻塞UART/LVGL）
 *   3. 主循环 mcp_proxy_loop() 从队列取出请求，HTTP POST到设备的mcp_endpoint
 *   4. 收到HTTP响应后，通过 EmMCP::respond() 回传AI模块
 */

#define MCP_PROXY_QUEUE_SIZE      4     /* 同时排队的最大代理请求数 */
#define MCP_PROXY_RESP_BUF_SIZE   1024  /* HTTP响应缓冲区（PSRAM分配） */
#define MCP_PROXY_DESC_BUF_SIZE   512   /* remote.call 工具描述缓冲区（PSRAM分配） */
#define MCP_PROXY_HTTP_TIMEOUT_MS 3000  /* 转发HTTP请求超时 */

struct ProxyRequest {
  char device[32];   /* 目标设备名，对应 McpDevice.name */
  char tool[64];     /* 目标设备上的工具名 */
  char params[256];  /* 工具参数，JSON字符串 */
  bool is_check;     /* true=mcp_check查询, false=mcp_set设置 */
  bool active;       /* 队列槽位是否占用 */
};

void mcp_proxy_init();          /* 初始化：分配PSRAM缓冲区 */
void mcp_proxy_register_tool(); /* 注册remote.call代理工具到emMCP */
bool mcp_proxy_enqueue(const char *device, const char *tool,
                       const char *params, bool is_check); /* 入队转发请求 */
void mcp_proxy_loop();          /* 主循环调用：处理队列，HTTP转发，回传结果 */
void mcp_proxy_trigger_reregister(); /* 设备变更时触发工具重注册 */
bool mcp_proxy_needs_reregister();   /* 查询是否需要重注册 */
void mcp_proxy_clear_reregister();   /* 清除重注册标志 */
void mcp_proxy_build_description();  /* 重建remote.call的描述字符串（列出所有可用设备+工具） */
