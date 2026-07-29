/**
 * @file uartPort.c
 * @brief UART port implementation for emMCP (Arduino-adapted)
 *
 * Minimal implementation that delegates send to emMCP_uart_send
 * (bridged to Stream::write by the Arduino wrapper) and
 * feeds received data into the emMCP core.
 */

#include "uartPort.h"
#include <string.h>

extern char *uart_data_buf;

int uartPortSendData(char *data, int len)
{
  if (data == NULL || len <= 0)
  {
    return -1;
  }
  return emMCP_uart_send(data, len);
}

int uartPortRecvData(char *data, int len)
{
  if (data == NULL)
  {
    return -1;
  }
  uart_data_buf = data;
  emMCP_UpdateUartRecv(true);
  return 0;
}

void uartPortSetDataBuf(char *buf)
{
  uart_data_buf = buf;
}

char *uartPortGetDataBuf(void)
{
  return uart_data_buf;
}
