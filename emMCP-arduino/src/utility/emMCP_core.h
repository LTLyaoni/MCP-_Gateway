/**
 * @file emMCP_core.h
 * @author Seahi-Mo (seahi-mo@foxmail.com)
 * @brief emMCP core header (Arduino-adapted)
 * @version 1.0.0
 * @date 2025-09-30
 *
 * @copyright Ai-Thinker co.,ltd (c) 2025
 *
 * Patches from upstream:
 * - Configurable limits via #ifndef guards
 * - Removed __attribute__((weak)), Arduino wrapper overrides callback directly
 */
#ifndef __EM_MCP_CORE_H__
#define __EM_MCP_CORE_H__

#include "cJSON.h"
#include "emMCPLOG.h"
#include "stdint.h"
#include <stdbool.h>
#include <string.h>

#define emMCP_VERSION "1.0.0"

#ifndef MCP_SERVER_TOOL_NUMBLE_MAX
#define MCP_SERVER_TOOL_NUMBLE_MAX 5
#endif
#ifndef MCP_SERVER_TOOL_PROPERTIES_NUM
#define MCP_SERVER_TOOL_PROPERTIES_NUM 6
#endif
#ifndef MCP_SERVER_TOOL_METHODS_NUM
#define MCP_SERVER_TOOL_METHODS_NUM 5
#endif
#ifndef MCP_SERVER_TOOL_METHODS_PARAMETERS_NUM
#define MCP_SERVER_TOOL_METHODS_PARAMETERS_NUM 5
#endif

#define emMCP_CTRL_OK "true"
#define emMCP_CTRL_ERROR "false"

/* No weak attribute on Arduino — wrapper overrides callback directly */
#define __emMCPWeak

typedef enum {
  MCP_SERVER_TOOL_TYPE_NONE = -1,
  MCP_SERVER_TOOL_TYPE_FALSE = 0,
  MCP_SERVER_TOOL_TYPE_TRUE,
  MCP_SERVER_TOOL_TYPE_NULL,
  MCP_SERVER_TOOL_TYPE_NUMBER,
  MCP_SERVER_TOOL_TYPE_STRING,
  MCP_SERVER_TOOL_TYPE_ARRAY,
  MCP_SERVER_TOOL_TYPE_OBJECT,
  MCP_SERVER_TOOL_TYPE_TEXT,
  MCP_SERVER_TOOL_TYPE_BOOLEAN,
  MCP_SERVER_TOOL_TYPE_MAX,
} mcp_server_tool_type_t;

typedef enum {
  emMCP_EVENT_NONE = 0,
  emMCP_EVENT_CMD_OK,
  emMCP_EVENT_CMD_ERROR,
  emMCP_EVENT_AI_START,
  emMCP_EVENT_AI_NETCFG,
  emMCP_EVENT_AI_NETERR,
  emMCP_EVENT_AI_WIFI_CONNNECT,
  emMCP_EVENT_AI_WIFI_CONNECTED,
  emMCP_EVENT_AI_WIFI_GOT_IP,
  emMCP_EVENT_AI_WIFI_DISCONNECT,
  emMCP_EVENT_AI_WAKE,
  emMCP_EVENT_AI_SLEEP,
  emMCP_EVENT_AI_OTAUPDATE,
  emMCP_EVENT_AI_OTAOK,
  emMCP_EVENT_AI_OTAERR,
  emMCP_EVENT_AI_MCP_CMD,
  emMCP_EVENT_AI_MCP_Text,
  emMCP_EVENT_AI_MCP_CHECK,
} emMCP_event_t;

typedef struct {
  char *name;
  char *description;
  mcp_server_tool_type_t type;
} properties_t;

typedef struct {
  char *name;
  char *description;
  mcp_server_tool_type_t type;
} parameters_t;

typedef struct {
  char *name;
  char *description;
  parameters_t parameters[MCP_SERVER_TOOL_METHODS_PARAMETERS_NUM];
} methods_t;

typedef struct {
  properties_t properties[MCP_SERVER_TOOL_PROPERTIES_NUM];
  methods_t methods[MCP_SERVER_TOOL_METHODS_NUM];
} inputSchema_t;

typedef struct emMCP_tool {
  char *name;
  char *description;
  void (*setRequestHandler)(void *);
  void (*checkRequestHandler)(void *);
  inputSchema_t inputSchema;
  struct emMCP_tool *next;
} emMCP_tool_t;

typedef struct {
  char *emMCPVersion;
  cJSON *tools_root;
  cJSON *tools_arry;
  cJSON_Hooks *emMCP_Hooks;
  char *tools_str;
  bool isUartRecv;
  void (*emMCPEventCallback)(emMCP_event_t, mcp_server_tool_type_t, void *);
} emMCP_t;

typedef struct {
  const char *str;
  uint8_t len;
  emMCP_event_t event;
  bool is_prefix;
} status_map_entry_t;

extern char *uart_data_buf;

int emMCP_Init(emMCP_t *emMCP);
void emMCP_TickHandle(int delay_ms);
int emMCP_AddToolToToolList(emMCP_tool_t *tool);
cJSON *emMCP_GetParam(cJSON *params, char *param_name);
int emMCP_RegistrationTools(void);
int emMCP_SetBaudrate(uint16_t baudrate);
int emMCP_SetAiWakeUp(uint8_t WakeUp_Time);
int emMCP_SetAiVolume(uint8_t volume);
uint8_t emMCP_CheckAiVolume(void);
int emMCP_CheckUartSendStatus(void);
void emMCP_UpdateUartRecv(bool isRecv);
int emMCP_ResponseValue(char *value);
int emMCP_ResetForReRegistration(void);

#endif /* !__EM_MCP_CORE_H__ */
