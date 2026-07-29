/**
 * @file emMCP.h
 * @brief Arduino C++ wrapper for the emMCP embedded MCP library
 *
 * Provides an Arduino-idiomatic API for communicating with
 * Ai-Thinker AI modules via the UART-MCP protocol.
 */

#ifndef EMMCP_ARDUINO_H
#define EMMCP_ARDUINO_H

#include <Arduino.h>
#include <Stream.h>

/* Forward-declare cJSON so users can work with params without
   including cJSON.h directly in their sketch */
struct cJSON;

/* ---- Enums ---- */

enum EmMCPEvent : uint8_t {
  EmMCPEvent_None = 0,
  EmMCPEvent_CmdOk,
  EmMCPEvent_CmdError,
  EmMCPEvent_AiStart,
  EmMCPEvent_AiNetCfg,
  EmMCPEvent_AiNetErr,
  EmMCPEvent_AiWifiConnect,
  EmMCPEvent_AiWifiConnected,
  EmMCPEvent_AiWifiGotIP,
  EmMCPEvent_AiWifiDisconnect,
  EmMCPEvent_AiWake,
  EmMCPEvent_AiSleep,
  EmMCPEvent_AiOtaUpdate,
  EmMCPEvent_AiOtaOk,
  EmMCPEvent_AiOtaErr,
  EmMCPEvent_AiMcpCmd,
  EmMCPEvent_AiMcpText,
  EmMCPEvent_AiMcpCheck
};

enum EmMCPPropType : uint8_t {
  EmMCPPropType_None = 0,
  EmMCPPropType_False,
  EmMCPPropType_True,
  EmMCPPropType_Null,
  EmMCPPropType_Number,
  EmMCPPropType_String,
  EmMCPPropType_Array,
  EmMCPPropType_Object,
  EmMCPPropType_Text,
  EmMCPPropType_Boolean
};

/* ---- Callback types ---- */

using EmMCPToolCallback = void (*)(cJSON *params);
using EmMCPEventCallback = void (*)(EmMCPEvent event, EmMCPPropType type, const char *data);

/* ---- Response constants ---- */

#define EMMCP_OK   "true"
#define EMMCP_ERROR "false"

/* ---- Configurable limits ---- */

#ifndef EMMCP_MAX_TOOLS
#define EMMCP_MAX_TOOLS 5
#endif
#ifndef EMMCP_MAX_PROPERTIES
#define EMMCP_MAX_PROPERTIES 6
#endif

class EmMCP {
public:
  /**
   * Constructor. Pass the Serial object connected to the AI module.
   * Supports Serial, Serial1, Serial2, etc.
   * @param serial  Stream reference for AI module communication
   * @param rxBufferSize  Internal line buffer size (default 256)
   */
  explicit EmMCP(Stream &serial, uint16_t rxBufferSize = 256);
  ~EmMCP();

  EmMCP(const EmMCP &) = delete;
  EmMCP &operator=(const EmMCP &) = delete;

  /* ---- Lifecycle ---- */

  /** Initialize the MCP subsystem. Call once in setup(). */
  bool begin();

  /* ---- Tool definition (fluent builder) ---- */

  /** Start defining a tool. Returns *this for chaining. */
  EmMCP &addTool(const char *name, const char *description);

  /** Add a property to the current tool. */
  EmMCP &addProperty(const char *name, const char *description, EmMCPPropType type);

  /** Set the "set" callback (AI commands MCU to act). */
  EmMCP &onSet(EmMCPToolCallback callback);

  /** Set the "check" callback (AI queries MCU state). */
  EmMCP &onCheck(EmMCPToolCallback callback);

  /** Register all defined tools with the AI module. Call after all addTool() chains. */
  bool registerTools();

  /** Reset tool registration state for re-registration.
   *  Clears internal tool count, callbacks, and cJSON tree.
   *  Must be followed by addTool()/registerTools() sequence. */
  void resetTools();

  /* ---- Main loop ---- */

  /** Call in loop(). Reads Serial and processes MCP messages. */
  void loop(int tickDelayMs = 10);

  /* ---- Event callback ---- */

  /** Set a global event callback for AI module status events. */
  void onEvent(EmMCPEventCallback callback);

  /* ---- AI module control ---- */

  bool setBaudrate(uint16_t baudrate);
  bool wakeUp(uint8_t duration);
  bool setVolume(uint8_t volume);
  uint8_t checkVolume();

  /* ---- Response helpers ---- */

  /** Send a raw response string. */
  static bool respond(const char *value);

  /** Respond with success ("true"). */
  static bool respondOk();

  /** Respond with failure ("false"). */
  static bool respondError();

  /* ---- Parameter extraction helpers ---- */

  /** Get a cJSON parameter by name. Returns NULL if not found. */
  static cJSON *getParam(cJSON *params, const char *name);

  /** Get boolean parameter value. Returns false if not found. */
  static bool getParamBool(cJSON *params, const char *name);

  /** Get integer parameter value. Returns 0 if not found. */
  static int getParamInt(cJSON *params, const char *name);

  /** Get string parameter value. Returns nullptr if not found. */
  static const char *getParamString(cJSON *params, const char *name);

  /* ---- Debug configuration ---- */

  /**
   * Set the Serial port for debug log output.
   * Defaults to &Serial if not called.
   * Pass nullptr to disable debug output.
   */
  static void setDebugSerial(Stream *serial);

  /* ---- Internal: used by C bridge functions ---- */

  static EmMCP *_instance;
  void _writeSerial(const char *data, int len);

  /* Event callback dispatcher (called from C trampoline) */
  static void _eventCallbackDispatcher(int event, int type, void *param);

private:
  Stream &_serial;
  uint16_t _rxBufSize;
  char *_lineBuf;
  uint16_t _lineIdx;
  bool _initialized;

  /* C core device struct */
  void *_dev;

  /* Tool definition state */
  int _toolCount;
  int _currentPropIdx;
  EmMCPToolCallback _setCallbacks[EMMCP_MAX_TOOLS];
  EmMCPToolCallback _checkCallbacks[EMMCP_MAX_TOOLS];

  /* Event callback */
  EmMCPEventCallback _eventCb;

  /* Internal C callback trampolines — one per tool slot */
  template <int N>
  static void _setTrampoline(void *arg) {
    if (_instance && _instance->_setCallbacks[N]) {
      _instance->_setCallbacks[N](static_cast<cJSON *>(arg));
    }
  }

  template <int N>
  static void _checkTrampoline(void *arg) {
    if (_instance && _instance->_checkCallbacks[N]) {
      _instance->_checkCallbacks[N](static_cast<cJSON *>(arg));
    }
  }

  /* Assign trampoline function pointers for a given tool index */
  void _assignTrampolines(int idx);

  /* Serial receive processing */
  void _processSerialInput();
};

#endif /* EMMCP_ARDUINO_H */
