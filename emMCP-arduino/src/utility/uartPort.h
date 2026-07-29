/**
 * @file uartPort.h
 * @brief UART port abstraction for emMCP (Arduino-adapted)
 *
 * Includes the Arduino port configuration which bridges
 * emMCP's port macros to Arduino APIs.
 */

#ifndef _UART_PORT_H_
#define _UART_PORT_H_

#include "emMCP_port_config.h"
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Forward declaration — defined in emMCP_core.c */
void emMCP_UpdateUartRecv(bool isRecv);

int uartPortSendData(char *data, int len);
int uartPortRecvData(char *data, int len);
void uartPortSetDataBuf(char *buf);
char *uartPortGetDataBuf(void);

#ifdef __cplusplus
}
#endif

#endif /* _UART_PORT_H_ */
