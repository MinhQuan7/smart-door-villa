/**
 * @file dtg_ota_http_error.h
 * @brief Host-testable mapping of Arduino HTTPClient GET codes to snake_case errors.
 *
 * Negative codes are HTTPClient transport errors (not HTTP status lines).
 * Positive codes are HTTP status codes from the server.
 *
 * Arduino-ESP32 HTTPClient.h:
 *   HTTPC_ERROR_CONNECTION_REFUSED (-1) ... HTTPC_ERROR_READ_TIMEOUT (-11)
 */
#pragma once

#include <stddef.h>
#include <stdio.h>

/**
 * Writes a stable machine error code into out (NUL-terminated).
 * outCap must be >= 24 for status codes; unknown negatives use http_client_<n>.
 */
inline void dtgOtaFormatHttpGetError(int code, char *out, size_t outCap)
{
  if (!out || outCap == 0)
    return;
  out[0] = '\0';

  if (code < 0)
  {
    const char *name = nullptr;
    switch (code)
    {
    case -1:
      name = "connection_refused";
      break;
    case -2:
      name = "send_header_failed";
      break;
    case -3:
      name = "send_payload_failed";
      break;
    case -4:
      name = "not_connected";
      break;
    case -5:
      name = "connection_lost";
      break;
    case -6:
      name = "http_no_stream";
      break;
    case -7:
      name = "no_http_server";
      break;
    case -8:
      name = "http_too_less_ram";
      break;
    case -9:
      name = "encoding_unsupported";
      break;
    case -10:
      name = "stream_write_error";
      break;
    case -11:
      name = "read_timeout";
      break;
    default:
      break;
    }
    if (name)
    {
      snprintf(out, outCap, "%s", name);
      return;
    }
    snprintf(out, outCap, "http_client_%d", code);
    return;
  }

  snprintf(out, outCap, "http_status_%d", code);
}
