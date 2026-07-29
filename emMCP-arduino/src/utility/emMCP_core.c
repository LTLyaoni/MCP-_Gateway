/**
 * @file emMCP_core.c
 * @author Seahi-Mo (seahi-mo@foxmail.com)
 * @brief emMCP core implementation (Arduino-adapted)
 * @version 1.0.0
 * @date 2025-09-30
 *
 * @copyright Ai-Thinker co.,ltd (c) 2025
 *
 * Patches from upstream:
 * - Removed #include "log.h" (STM32-specific)
 * - sprintf -> snprintf for buffer safety
 * - strcpy -> strncpy for buffer safety
 * - Fixed dangling tools_arry pointer after RegistrationTools
 * - Removed __attribute__((weak)), wrapper overrides callback
 */
#include "emMCP_core.h"
#include "uartPort.h"
#include <stddef.h>
#include <stdio.h>

#define DESCRIOTION "description"
#define METHODS "methods"

emMCP_tool_t mcp_tool_arry[MCP_SERVER_TOOL_NUMBLE_MAX];
emMCP_event_t emMCP_event = emMCP_EVENT_NONE;

static char *mcp_sever_type_str[MCP_SERVER_TOOL_TYPE_MAX] = {
    "false", "true", "null", "number", "string",
    "array", "object", "text", "boolean"};

emMCP_LogLevel log_level = emMCP_LOG_LEVEL_DEBUG;

static const status_map_entry_t status_map[] = {
    {"OK", 2, emMCP_EVENT_CMD_OK, false},
    {"ERROR", 5, emMCP_EVENT_CMD_ERROR, true},
    {"AI Start", 8, emMCP_EVENT_AI_START, false},
    {"WIFI_CONNECTED", 12, emMCP_EVENT_AI_WIFI_CONNECTED, false},
    {"WIFI_GOT_IP", 11, emMCP_EVENT_AI_WIFI_GOT_IP, false},
    {"1.WiFi connect OK", 16, emMCP_EVENT_AI_WIFI_CONNNECT, false},
    {"2.WakeUP", 8, emMCP_EVENT_AI_WAKE, false},
    {"3.Sleep", 6, emMCP_EVENT_AI_SLEEP, false},
    {"4.NetCFG", 7, emMCP_EVENT_AI_NETCFG, false},
    {"5.NetERR", 7, emMCP_EVENT_AI_NETERR, false},
    {"6.OTAUPDATE", 10, emMCP_EVENT_AI_OTAUPDATE, false},
    {"7.OTA OK", 7, emMCP_EVENT_AI_OTAOK, false},
    {"8.OTA ERR", 8, emMCP_EVENT_AI_OTAERR, false},
    {NULL, 0, emMCP_EVENT_NONE, false}
};

char *uart_data_buf = NULL;
emMCP_t *emMCP_dev = NULL;
static int delay_time = 10;
static uint8_t emMCP_AiVolume = 0;

static emMCP_event_t emMCP_ReturnEvent(mcp_server_tool_type_t *param_type,
                                       char *text_param);

__emMCPWeak void emMCP_EventCallback(emMCP_event_t event,
                                     mcp_server_tool_type_t type, void *param)
{
  char *param_str = (char *)param;
  emMCP_log_debug("emMCP_EventCallback: event:%d,type:%d,param:%s", event, type,
                  param_str);
}

static void emMCP_Set_CMDCallback(void *arg)
{
  emMCP_log_warn("Please set the callback function");
  emMCP_ResponseValue(emMCP_CTRL_ERROR);
}

static void emMCP_check_CMDCallback(void *arg)
{
  emMCP_log_warn("Please set the callback function");
  emMCP_ResponseValue(emMCP_CTRL_ERROR);
}

int emMCP_Init(emMCP_t *emMCP)
{
  if (emMCP == NULL)
  {
    emMCP_log_error("emMCP_init: emMCP is NULL");
    return -1;
  }

  emMCP_dev = emMCP;

  if (emMCP_dev->emMCPVersion == NULL)
    emMCP_dev->emMCPVersion = emMCP_VERSION;

  if (emMCP_dev->tools_root == NULL)
  {
    emMCP_dev->tools_root = cJSON_CreateObject();
    emMCP_dev->tools_arry = cJSON_CreateArray();
    cJSON_AddItemToObject(emMCP_dev->tools_root, "tools", emMCP_dev->tools_arry);
  }

  emMCP_dev->emMCPEventCallback = emMCP_EventCallback;

  return 0;
}

int emMCP_AddToolToToolList(emMCP_tool_t *tool)
{
  if (tool == NULL || emMCP_dev->tools_arry == NULL)
  {
    emMCP_log_error("tool or toolsList is NULL");
    return -32604;
  }

  emMCP_tool_t *tmp_tool = tool;

  if (tmp_tool->setRequestHandler == NULL)
    tmp_tool->setRequestHandler = emMCP_Set_CMDCallback;
  if (tmp_tool->checkRequestHandler == NULL)
    tmp_tool->checkRequestHandler = emMCP_check_CMDCallback;

  if (mcp_tool_arry[0].name == NULL)
  {
    memcpy(&mcp_tool_arry[0], tmp_tool, sizeof(emMCP_tool_t));
  }
  else
  {
    for (int i = 0; i < MCP_SERVER_TOOL_NUMBLE_MAX; i++)
    {
      if (mcp_tool_arry[i].name == NULL)
      {
        memcpy(&mcp_tool_arry[i], tmp_tool, sizeof(emMCP_tool_t));
        break;
      }
    }
  }

  cJSON *json_tool = cJSON_CreateObject();
  if (json_tool == NULL)
  {
    emMCP_log_error("json_tool is NULL");
    memset(mcp_tool_arry, 0, sizeof(emMCP_tool_t) * MCP_SERVER_TOOL_NUMBLE_MAX);
    return -32604;
  }

  cJSON_bool json_ret;
  if (emMCP_dev != NULL && emMCP_dev->tools_arry != NULL)
  {
    json_ret = cJSON_AddItemToArray(emMCP_dev->tools_arry, json_tool);
  }
  else
  {
    emMCP_log_error("emMCP_dev or tools_arry is NULL");
    memset(mcp_tool_arry, 0, sizeof(emMCP_tool_t) * MCP_SERVER_TOOL_NUMBLE_MAX);
    return -32604;
  }

  if (json_ret == -1)
  {
    emMCP_log_error("json_toolsList add json_tool failed");
    memset(mcp_tool_arry, 0, sizeof(emMCP_tool_t) * MCP_SERVER_TOOL_NUMBLE_MAX);
    return -32604;
  }

  if (tmp_tool->name != NULL)
  {
    cJSON_AddStringToObject(json_tool, "name", tmp_tool->name);
  }
  else
  {
    emMCP_log_error("tool name is NULL");
    memset(mcp_tool_arry, 0, sizeof(emMCP_tool_t) * MCP_SERVER_TOOL_NUMBLE_MAX);
    return -32604;
  }

  cJSON_AddStringToObject(json_tool, DESCRIOTION, tmp_tool->description);

  cJSON *inputSchema = cJSON_CreateObject();
  cJSON_AddItemToObject(json_tool, "inputSchema", inputSchema);

  cJSON *properties = cJSON_CreateObject();
  uint8_t properties_cnt = 0;

  if (sizeof(tmp_tool->inputSchema.properties) / sizeof(properties_t) > 0)
  {
    for (properties_cnt = 0; properties_cnt < MCP_SERVER_TOOL_PROPERTIES_NUM; properties_cnt++)
    {
      if (tmp_tool->inputSchema.properties[properties_cnt].name != NULL)
      {
        cJSON *prop = cJSON_CreateObject();
        cJSON_AddStringToObject(prop, DESCRIOTION, tmp_tool->inputSchema.properties[properties_cnt].description);
        cJSON_AddStringToObject(prop, "type", (tmp_tool->inputSchema.properties[properties_cnt].type >= 0 &&
                          tmp_tool->inputSchema.properties[properties_cnt].type < MCP_SERVER_TOOL_TYPE_MAX)
                         ? mcp_sever_type_str[tmp_tool->inputSchema.properties[properties_cnt].type]
                         : "null");
        cJSON_AddItemToObject(properties, tmp_tool->inputSchema.properties[properties_cnt].name, prop);
      }
      else
      {
        break;
      }
    }
  }

  if (properties_cnt > 0)
    cJSON_AddItemToObject(inputSchema, "properties", properties);

  cJSON *methods = cJSON_CreateObject();
  uint8_t methods_num = 0;

  if (sizeof(tmp_tool->inputSchema.methods) / sizeof(methods_t) > 0)
  {
    for (methods_num = 0; methods_num < MCP_SERVER_TOOL_METHODS_NUM; methods_num++)
    {
      if (tmp_tool->inputSchema.methods[methods_num].name != NULL)
      {
        cJSON *method = cJSON_CreateObject();
        cJSON_AddItemToObject(methods, tmp_tool->inputSchema.methods[methods_num].name, method);
        cJSON_AddStringToObject(method, DESCRIOTION, tmp_tool->inputSchema.methods[methods_num].description);

        if (sizeof(tmp_tool->inputSchema.methods[methods_num].parameters) / sizeof(parameters_t) > 0)
        {
          cJSON *parameters = cJSON_CreateObject();
          cJSON_AddItemToObject(method, "parameters", parameters);

          for (size_t j = 0; j < MCP_SERVER_TOOL_METHODS_PARAMETERS_NUM; j++)
          {
            if (tmp_tool->inputSchema.methods[methods_num].parameters[j].name != NULL)
            {
              cJSON *param = cJSON_CreateObject();
              cJSON_AddItemToObject(parameters, tmp_tool->inputSchema.methods[methods_num].parameters[j].name, param);
              cJSON_AddStringToObject(param, DESCRIOTION, tmp_tool->inputSchema.methods[methods_num].parameters[j].description);
              cJSON_AddStringToObject(param, "type", (tmp_tool->inputSchema.methods[methods_num].parameters[j].type >= 0 &&
                              tmp_tool->inputSchema.methods[methods_num].parameters[j].type < MCP_SERVER_TOOL_TYPE_MAX)
                             ? mcp_sever_type_str[tmp_tool->inputSchema.methods[methods_num].parameters[j].type]
                             : "null");
            }
          }
        }
      }
      else
      {
        break;
      }
    }
  }

  if (methods_num > 0)
    cJSON_AddItemToObject(inputSchema, METHODS, methods);

  return 0;
}

static void
emMCP_ResponsiveToolRequest(char *tool_name, cJSON *arguments)
{
  if (tool_name == NULL || arguments == NULL)
  {
    emMCP_log_error("tool_name or arguments is NULL");
    return;
  }

  uint8_t tools_numble = 0;
  for (tools_numble = 0;
       tools_numble < MCP_SERVER_TOOL_NUMBLE_MAX;
       tools_numble++)
  {
    if (mcp_tool_arry[tools_numble].name != NULL &&
        strcmp(mcp_tool_arry[tools_numble].name, tool_name) == 0)
    {
      break;
    }
  }

  if (tools_numble >= MCP_SERVER_TOOL_NUMBLE_MAX)
  {
    emMCP_log_error("Tool not found: %s", tool_name);
    return;
  }

  if (strcmp(mcp_tool_arry[tools_numble].name, tool_name) == 0)
  {
    if (arguments->type == cJSON_Object && arguments->child == NULL)
    {
      mcp_tool_arry[tools_numble].checkRequestHandler(arguments);
      return;
    }
    if (cJSON_GetObjectItem(arguments, METHODS) != NULL)
    {
      mcp_tool_arry[tools_numble].setRequestHandler(
          cJSON_GetObjectItem(arguments, METHODS));
    }
    else if ((arguments->type == cJSON_Object && arguments->child == NULL) || (arguments->type == cJSON_Object && arguments->child != NULL && arguments->child->type != cJSON_NULL))
    {
      mcp_tool_arry[tools_numble].setRequestHandler(arguments);
    }
    else
    {
      mcp_tool_arry[tools_numble].checkRequestHandler(arguments);
    }
    return;
  }
}

cJSON *emMCP_GetParam(cJSON *params, char *param_name)
{
  if (params == NULL || param_name == NULL)
  {
    return NULL;
  }
  return cJSON_GetObjectItemCaseSensitive(params, param_name);
}

int emMCP_CheckUartSendStatus(void)
{
  return emMCP_event == emMCP_EVENT_CMD_OK ? 1 : 0;
}

int emMCP_RegistrationTools(void)
{
  if (emMCP_dev == NULL ||
      emMCP_dev->tools_root == NULL ||
      emMCP_dev->tools_arry == NULL)
  {
    emMCP_log_error("tools_root is NULL");
    return -1;
  }
  emMCP_dev->tools_str =
      cJSON_PrintUnformatted(emMCP_dev->tools_root);
  size_t cmd_size = strlen(emMCP_dev->tools_str) + 64;
  char *cmd =
      emMCP_malloc(cmd_size);
  if (cmd != NULL &&
      emMCP_dev->tools_str != NULL)
  {
    memset(cmd, 0, cmd_size);
    snprintf(cmd, cmd_size, "mcp-tool {\"role\":\"MCU\",\"msgType\":\"MCP\",\"data\":%s}\r\n", emMCP_dev->tools_str);
    uartPortSendData(cmd, strlen(cmd));
  }
  emMCP_free(cmd);
  if (emMCP_dev->tools_str != NULL)
    cJSON_free(emMCP_dev->tools_str);
  cJSON_Delete(emMCP_dev->tools_root);
  emMCP_dev->tools_root = NULL;
  emMCP_dev->tools_arry = NULL; /* FIX: clear dangling pointer */
  emMCP_dev->isUartRecv = false;
  return 0;
}

static emMCP_event_t emMCP_ReturnEvent(
    mcp_server_tool_type_t *param_type,
    char *text_param)
{
  if (strlen(uart_data_buf) == 0)
  {
    return emMCP_EVENT_NONE;
  }
  cJSON *root = cJSON_Parse(uart_data_buf);
  if (root == NULL)
  {
    return emMCP_EVENT_NONE;
  }
  cJSON *role = cJSON_GetObjectItemCaseSensitive(root, "role");
  if (role == NULL ||
      strcmp(role->valuestring, "AI board") != 0)
  {
    cJSON_Delete(root);
    return emMCP_EVENT_NONE;
  }
  cJSON *msgType =
      cJSON_GetObjectItemCaseSensitive(root, "msgType");
  cJSON *msgType_param = NULL;

  if (msgType != NULL &&
      strcmp(msgType->valuestring, "status") == 0)
  {
    *param_type = MCP_SERVER_TOOL_TYPE_STRING;
    msgType_param =
        cJSON_GetObjectItemCaseSensitive(root, "data");
    if (msgType_param != NULL)
    {
      const char *__restrict status_str =
          msgType_param->valuestring;
      emMCP_event = emMCP_EVENT_NONE;
      const uint8_t input_len = strlen(status_str);
      for (uint8_t i = 0; status_map[i].str != NULL; i++)
      {
        const status_map_entry_t *entry = &status_map[i];
        if (!entry->is_prefix &&
            input_len < entry->len)
        {
          continue;
        }
        if (entry->is_prefix)
        {
          if (strncmp(status_str, entry->str, entry->len) == 0)
          {
            emMCP_event = entry->event;
            break;
          }
        }
        else if (strncmp(status_str, entry->str, entry->len) ==
                 0)
        {
          emMCP_event = entry->event;
          break;
        }
      }
      if (emMCP_event == emMCP_EVENT_CMD_OK)
      {
        cJSON *status_parm =
            cJSON_GetObjectItemCaseSensitive(root, "volume");
        if (status_parm != NULL &&
            cJSON_IsNumber(status_parm))
        {
          emMCP_AiVolume = status_parm->valueint;
        }
      }
    }
  }
  else if (msgType != NULL && strcmp(msgType->valuestring, "mcp_set") == 0)
  {
    emMCP_event = emMCP_EVENT_AI_MCP_CMD;
    *param_type = MCP_SERVER_TOOL_TYPE_OBJECT;
    cJSON *mcp_toolsname =
        cJSON_GetObjectItemCaseSensitive(root, "tools");
    if (mcp_toolsname == NULL ||
        mcp_toolsname->type != cJSON_String)
    {
      cJSON_Delete(root);
      return emMCP_EVENT_NONE;
    }
    msgType_param =
        cJSON_GetObjectItemCaseSensitive(root, "data");
    if (msgType_param == NULL ||
        msgType_param->type != cJSON_Object)
    {
      cJSON_Delete(root);
      return emMCP_EVENT_NONE;
    }
    emMCP_ResponsiveToolRequest(mcp_toolsname->valuestring,
                                msgType_param);
  }
  else if (msgType != NULL && strcmp(msgType->valuestring, "mcp_check") == 0)
  {
    emMCP_event = emMCP_EVENT_AI_MCP_CHECK;
    *param_type = MCP_SERVER_TOOL_TYPE_OBJECT;
    cJSON *mcp_toolsname =
        cJSON_GetObjectItemCaseSensitive(root, "tools");
    if (mcp_toolsname == NULL ||
        mcp_toolsname->type != cJSON_String)
    {
      cJSON_Delete(root);
      return emMCP_EVENT_NONE;
    }
    msgType_param =
        cJSON_GetObjectItemCaseSensitive(root, "data");
    if (msgType_param == NULL ||
        msgType_param->type != cJSON_Object)
    {
      cJSON_Delete(root);
      return emMCP_EVENT_NONE;
    }
    emMCP_ResponsiveToolRequest(mcp_toolsname->valuestring,
                                msgType_param);
  }
  else if (msgType != NULL && strcmp(msgType->valuestring, "MCP Text") == 0)
  {
    emMCP_event = emMCP_EVENT_AI_MCP_Text;
    *param_type = MCP_SERVER_TOOL_TYPE_TEXT;
    msgType_param =
        cJSON_GetObjectItemCaseSensitive(root, "data");
    if (msgType_param == NULL ||
        msgType_param->type != cJSON_Object)
    {
      cJSON_Delete(root);
      return emMCP_EVENT_NONE;
    }
  }
  if (emMCP_event != emMCP_EVENT_NONE)
  {
    if (*param_type == MCP_SERVER_TOOL_TYPE_STRING)
      strncpy(text_param, msgType_param->valuestring, 255); /* FIX: bounded copy */
    else
    {
      char *param_str =
          cJSON_PrintUnformatted(msgType_param);
      strncpy(text_param, param_str, 255); /* FIX: bounded copy */
      cJSON_free(param_str);
    }
  }
  cJSON_Delete(root);
  return emMCP_event;
}

void emMCP_UpdateUartRecv(bool isRecv)
{
  emMCP_dev->isUartRecv = isRecv;
}

void emMCP_TickHandle(int delay_ms)
{
  if (emMCP_dev == NULL ||
      emMCP_dev->emMCPEventCallback == NULL) /* FIX: removed dangling tools_arry check */
  {
    emMCP_log_error("emMCP Partial parameter is NULL");
    return;
  }
  if (delay_ms != delay_time)
  {
    delay_time = delay_ms;
  }
  if (emMCP_dev->isUartRecv)
  {
    mcp_server_tool_type_t _param_type =
        MCP_SERVER_TOOL_TYPE_STRING;
    char *uart_data_paramp = emMCP_malloc(256);
    memset(uart_data_paramp, 0, 256);
    emMCP_ReturnEvent(&_param_type, uart_data_paramp);
    emMCP_dev->emMCPEventCallback(emMCP_event, _param_type,
                                  uart_data_paramp);
    emMCP_dev->isUartRecv = 0;
    emMCP_event = emMCP_EVENT_NONE;
    emMCP_free(uart_data_paramp);
  }
}

int emMCP_SetBaudrate(uint16_t baudrate)
{
  if (baudrate <= 0)
  {
    return -1;
  }

  char cmd[128] = {0};
  snprintf(cmd, sizeof(cmd), "baudrate-set {\"role\":\"MCU\",\"msgType\":\"status\",\"data\":%d}\r\n", baudrate);
  uartPortSendData(cmd, strlen(cmd));

  int timerout = 0;
  while (!emMCP_CheckUartSendStatus() && timerout < 4000 / 10)
  {
    emMCP_delay(delay_time);
    timerout++;
  }

  if (timerout >= 4000 / 10)
  {
    return -1;
  }

  return 0;
}

int emMCP_SetAiWakeUp(uint8_t WakeUp_Time)
{
  char cmd[128] = {0};
  snprintf(cmd, sizeof(cmd), "wake-up {\"role\":\"MCU\",\"msgType\":\"wake-up\",\"data\":%d}\r\n", WakeUp_Time);
  int ret = uartPortSendData(cmd, strlen(cmd));
  if (ret > 0)
  {
    return -1;
  }
  else
  {
    return 0;
  }
}

int emMCP_SetAiVolume(uint8_t volume)
{
  if (volume > 100)
  {
    return -1;
  }
  char cmd[128] = {0};
  snprintf(cmd, sizeof(cmd), "volume-set {\"role\":\"MCU\",\"msgType\":\"status\",\"data\":%d}\r\n", volume);
  int ret = uartPortSendData(cmd, strlen(cmd));
  if (ret > 0)
  {
    return -1;
  }
  else
  {
    return 0;
  }
}

uint8_t emMCP_CheckAiVolume(void)
{
  char cmd[128] = {0};
  snprintf(cmd, sizeof(cmd), "volume-check {\"role\":\"MCU\",\"msgType\":\"data\"}\r\n");
  int ret = uartPortSendData(cmd, strlen(cmd));
  if (ret > 0)
  {
    return 0;
  }
  int timerout = 0;
  while (!emMCP_CheckUartSendStatus() && timerout < 4000 / delay_time)
  {
    emMCP_delay(delay_time);
    timerout++;
  }
  if (timerout >= 4000 / delay_time)
  {
    return 0;
  }
  return emMCP_AiVolume;
}

/*
 * 重置emMCP注册状态，用于工具列表重注册。
 * emMCP_RegistrationTools() 发送完工具列表后会删除 tools_root，
 * 所以重注册前必须：清空 mcp_tool_arry + 重建 cJSON树。
 */
int emMCP_ResetForReRegistration(void) {
  if (emMCP_dev == NULL) return -1;

  memset(mcp_tool_arry, 0, sizeof(emMCP_tool_t) * MCP_SERVER_TOOL_NUMBLE_MAX);

  if (emMCP_dev->tools_root) {
    cJSON_Delete(emMCP_dev->tools_root);
  }
  emMCP_dev->tools_root = cJSON_CreateObject();
  emMCP_dev->tools_arry = cJSON_CreateArray();
  cJSON_AddItemToObject(emMCP_dev->tools_root, "tools", emMCP_dev->tools_arry);

  return 0;
}

int emMCP_ResponseValue(char *value)
{
  if (emMCP_dev == NULL || value == NULL)
  {
    emMCP_log_error("emMCP_dev is NULL");
    return -1;
  }
  char cmd[256] = {0};
  cJSON *value_type = cJSON_Parse(value);
  if (value_type == NULL)
  {
    snprintf(cmd, sizeof(cmd), "mcp-responsive {\"role\":\"MCU\",\"msgType\":\"status\",\"data\":\"%s\"}\r\n", value);
  }
  else
  {
    snprintf(cmd, sizeof(cmd), "mcp-responsive {\"role\":\"MCU\",\"msgType\":\"status\",\"data\":%s}\r\n", value);
  }
  if (value_type != NULL)
    cJSON_Delete(value_type);
  return uartPortSendData(cmd, strlen(cmd));
}
