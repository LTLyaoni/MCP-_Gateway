/**
 * @file emMCP_port_config.h
 * @brief Arduino-specific port configuration for emMCP
 *
 * Bridges the C core's port macros to Arduino APIs:
 * - emMCP_malloc / emMCP_free -> standard malloc/free
 * - emMCP_delay -> Arduino delay()
 * - emMCP_uart_send -> bridge function using Stream&
 * - emMCP_printf -> bridge function using Serial
 */

#ifndef EMMCP_ARDUINO_PORT_CONFIG_H
#define EMMCP_ARDUINO_PORT_CONFIG_H

#include <stdlib.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Memory management: use PSRAM-aware allocation on ESP32 */
#ifdef ESP32
#include <esp_heap_caps.h>
#define emMCP_malloc  ps_malloc
#else
#define emMCP_malloc  malloc
#endif
#define emMCP_free    free

/* Delay: bridge to Arduino delay() */
extern void emMCP_arduino_delay(int ms);
#define emMCP_delay  emMCP_arduino_delay

/* UART send: bridge to Stream::write() via wrapper instance */
extern int emMCP_arduino_uart_send(const char *data, int len);
#define emMCP_uart_send(data, len)  emMCP_arduino_uart_send(data, len)

/* Printf: bridge to debug Serial output */
extern int emMCP_arduino_printf(const char *fmt, ...);
#define emMCP_printf  emMCP_arduino_printf

#ifdef __cplusplus
}
#endif

#endif /* EMMCP_ARDUINO_PORT_CONFIG_H */
