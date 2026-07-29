/**
 * @file emMCP.cpp
 * @brief Arduino C++ wrapper implementation for emMCP
 */

#include "emMCP.h"

/* Include the C core headers from utility/ */
extern "C" {
#include "utility/emMCP_core.h"
#include "utility/uartPort.h"
#include "utility/cJSON.h"
}

/* ---- Static instance ---- */

EmMCP *EmMCP::_instance = nullptr;
static Stream *_debugSerial = nullptr;

/* ---- C bridge functions (called by C core via macros) ---- */

extern "C" int emMCP_arduino_uart_send(const char *data, int len) {
  if (!EmMCP::_instance || !data || len <= 0) return -1;
  EmMCP::_instance->_writeSerial(data, len);
  return 0;
}

extern "C" void emMCP_arduino_delay(int ms) {
  delay(ms);
}

extern "C" int emMCP_arduino_printf(const char *fmt, ...) {
  if (!_debugSerial) return 0;
  char buf[128];
  va_list ap;
  va_start(ap, fmt);
  int n = vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  _debugSerial->write(buf, n);
  return n;
}

/* C-linkage trampoline that matches the C core callback signature */
extern "C" void _emMCP_event_trampoline(emMCP_event_t event, mcp_server_tool_type_t type, void *param) {
  EmMCP::_eventCallbackDispatcher(static_cast<int>(event), static_cast<int>(type), param);
}

/* ---- EmMCP class implementation ---- */

EmMCP::EmMCP(Stream &serial, uint16_t rxBufferSize)
    : _serial(serial),
      _rxBufSize(rxBufferSize),
      _lineBuf(nullptr),
      _lineIdx(0),
      _initialized(false),
      _dev(nullptr),
      _toolCount(0),
      _currentPropIdx(0),
      _eventCb(nullptr) {
  memset(_setCallbacks, 0, sizeof(_setCallbacks));
  memset(_checkCallbacks, 0, sizeof(_checkCallbacks));
}

EmMCP::~EmMCP() {
  if (_lineBuf) {
    free(_lineBuf);
    _lineBuf = nullptr;
  }
  if (_dev) {
    free(_dev);
    _dev = nullptr;
  }
  if (_instance == this) {
    _instance = nullptr;
  }
}

bool EmMCP::begin() {
  _instance = this;

  if (!_debugSerial) {
    _debugSerial = &Serial;
  }

  _lineBuf = (char *)ps_malloc(_rxBufSize);
  if (!_lineBuf) return false;
  memset(_lineBuf, 0, _rxBufSize);
  _lineIdx = 0;

  _dev = ps_malloc(sizeof(emMCP_t));
  if (!_dev) return false;
  memset(_dev, 0, sizeof(emMCP_t));

  emMCP_t *dev = static_cast<emMCP_t *>(_dev);

  /* Override the weak callback with our trampoline */
  dev->emMCPEventCallback = _emMCP_event_trampoline;

  int ret = emMCP_Init(dev);
  if (ret != 0) return false;

  _initialized = true;
  return true;
}

/* ---- Tool definition (fluent builder) ---- */

EmMCP &EmMCP::addTool(const char *name, const char *description) {
  if (_toolCount >= EMMCP_MAX_TOOLS) return *this;

  _currentPropIdx = 0;
  _setCallbacks[_toolCount] = nullptr;
  _checkCallbacks[_toolCount] = nullptr;

  /* Use the global mcp_tool_arry directly */
  extern emMCP_tool_t mcp_tool_arry[];
  emMCP_tool_t *slot = &mcp_tool_arry[_toolCount];
  memset(slot, 0, sizeof(emMCP_tool_t));

  slot->name = const_cast<char *>(name);
  slot->description = const_cast<char *>(description);

  /* Assign trampolines */
  _assignTrampolines(_toolCount);

  _toolCount++;
  return *this;
}

EmMCP &EmMCP::addProperty(const char *name, const char *description, EmMCPPropType type) {
  extern emMCP_tool_t mcp_tool_arry[];

  if (_toolCount == 0 || _toolCount > EMMCP_MAX_TOOLS) return *this;

  int toolIdx = _toolCount - 1;
  if (_currentPropIdx >= MCP_SERVER_TOOL_PROPERTIES_NUM) return *this;

  emMCP_tool_t *slot = &mcp_tool_arry[toolIdx];
  slot->inputSchema.properties[_currentPropIdx].name = const_cast<char *>(name);
  slot->inputSchema.properties[_currentPropIdx].description = const_cast<char *>(description);
  slot->inputSchema.properties[_currentPropIdx].type = static_cast<mcp_server_tool_type_t>(type);

  _currentPropIdx++;
  return *this;
}

EmMCP &EmMCP::onSet(EmMCPToolCallback callback) {
  if (_toolCount == 0) return *this;
  _setCallbacks[_toolCount - 1] = callback;
  return *this;
}

EmMCP &EmMCP::onCheck(EmMCPToolCallback callback) {
  if (_toolCount == 0) return *this;
  _checkCallbacks[_toolCount - 1] = callback;
  return *this;
}

bool EmMCP::registerTools() {
  if (!_initialized) return false;

  extern emMCP_tool_t mcp_tool_arry[];

  /* Add each tool to the C core's JSON list */
  for (int i = 0; i < _toolCount; i++) {
    /* Ensure trampolines are set (they may have been overwritten) */
    _assignTrampolines(i);
    emMCP_AddToolToToolList(&mcp_tool_arry[i]);
  }

  int ret = emMCP_RegistrationTools();
  return ret == 0;
}

/*
 * 重置工具注册状态，用于设备增删后重注册。
 *
 * emMCP_RegistrationTools() 发送工具列表后会删除 tools_root (cJSON树)，
 * 所以重注册前必须：清空 mcp_tool_arry → 重建 cJSON树 → 重新addTool+registerTools。
 * 否则旧的工具指针会悬空，新工具无法添加。
 */
void EmMCP::resetTools() {
  if (!_initialized) return;

  _toolCount = 0;
  _currentPropIdx = 0;
  memset(_setCallbacks, 0, sizeof(_setCallbacks));
  memset(_checkCallbacks, 0, sizeof(_checkCallbacks));

  emMCP_ResetForReRegistration();
}

/* ---- Main loop ---- */

void EmMCP::loop(int tickDelayMs) {
  if (!_initialized) return;
  _processSerialInput();
  /* TickHandle is called inline from _processSerialInput for each received line.
     Call once more with the user-specified delay to handle any pending state. */
  emMCP_TickHandle(tickDelayMs);
}

/* ---- Event callback ---- */

void EmMCP::onEvent(EmMCPEventCallback callback) {
  _eventCb = callback;
}

/* ---- AI module control ---- */

bool EmMCP::setBaudrate(uint16_t baudrate) {
  return emMCP_SetBaudrate(baudrate) == 0;
}

bool EmMCP::wakeUp(uint8_t duration) {
  return emMCP_SetAiWakeUp(duration) == 0;
}

bool EmMCP::setVolume(uint8_t volume) {
  return emMCP_SetAiVolume(volume) == 0;
}

uint8_t EmMCP::checkVolume() {
  return emMCP_CheckAiVolume();
}

/* ---- Response helpers ---- */

bool EmMCP::respond(const char *value) {
  return emMCP_ResponseValue(const_cast<char *>(value)) == 0;
}

bool EmMCP::respondOk() {
  return respond(EMMCP_OK);
}

bool EmMCP::respondError() {
  return respond(EMMCP_ERROR);
}

/* ---- Parameter extraction helpers ---- */

cJSON *EmMCP::getParam(cJSON *params, const char *name) {
  return emMCP_GetParam(params, const_cast<char *>(name));
}

bool EmMCP::getParamBool(cJSON *params, const char *name) {
  cJSON *item = getParam(params, name);
  if (!item) return false;
  if (cJSON_IsBool(item)) return cJSON_IsTrue(item);
  return false;
}

int EmMCP::getParamInt(cJSON *params, const char *name) {
  cJSON *item = getParam(params, name);
  if (!item || !cJSON_IsNumber(item)) return 0;
  return item->valueint;
}

const char *EmMCP::getParamString(cJSON *params, const char *name) {
  cJSON *item = getParam(params, name);
  if (!item || !cJSON_IsString(item)) return nullptr;
  return item->valuestring;
}

/* ---- Debug configuration ---- */

void EmMCP::setDebugSerial(Stream *serial) {
  _debugSerial = serial;
}

/* ---- Internal methods ---- */

void EmMCP::_writeSerial(const char *data, int len) {
  _serial.write(reinterpret_cast<const uint8_t *>(data), len);
}

void EmMCP::_assignTrampolines(int idx) {
  extern emMCP_tool_t mcp_tool_arry[];
  emMCP_tool_t *slot = &mcp_tool_arry[idx];

  /* Assign the appropriate trampoline based on index */
  switch (idx) {
    case 0:
      slot->setRequestHandler = _setTrampoline<0>;
      slot->checkRequestHandler = _checkTrampoline<0>;
      break;
    case 1:
      slot->setRequestHandler = _setTrampoline<1>;
      slot->checkRequestHandler = _checkTrampoline<1>;
      break;
    case 2:
      slot->setRequestHandler = _setTrampoline<2>;
      slot->checkRequestHandler = _checkTrampoline<2>;
      break;
    case 3:
      slot->setRequestHandler = _setTrampoline<3>;
      slot->checkRequestHandler = _checkTrampoline<3>;
      break;
    default:
      break;
  }
}

void EmMCP::_processSerialInput() {
  while (_serial.available()) {
    char c = _serial.read();

    if (c == '\r') continue; /* Skip CR, wait for LF */

    if (c == '\n' || _lineIdx >= _rxBufSize - 1) {
      _lineBuf[_lineIdx] = '\0';
      if (_lineIdx > 0) {
        uartPortRecvData(_lineBuf, _lineIdx);
        /* Dispatch immediately so multi-line bursts don't overwrite uart_data_buf */
        emMCP_TickHandle(0);
      }
      _lineIdx = 0;
      continue;
    }

    _lineBuf[_lineIdx++] = c;
  }
}

void EmMCP::_eventCallbackDispatcher(int event, int type, void *param) {
  if (!_instance || !_instance->_eventCb) return;
  const char *data = param ? static_cast<const char *>(param) : "";
  _instance->_eventCb(
      static_cast<EmMCPEvent>(event),
      static_cast<EmMCPPropType>(type),
      data);
}
