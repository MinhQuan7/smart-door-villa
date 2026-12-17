/**
 * Host self-check for dtg_ota_http_error.h
 * g++ -std=c++17 -I../src -o ota_http_error_test ota_http_error_test.cpp
 */
#include <cassert>
#include <cstdio>
#include <cstring>

#include "../src/dtg_ota_http_error.h"

int main()
{
  char buf[32];

  dtgOtaFormatHttpGetError(-1, buf, sizeof(buf));
  assert(strcmp(buf, "connection_refused") == 0);

  dtgOtaFormatHttpGetError(-11, buf, sizeof(buf));
  assert(strcmp(buf, "read_timeout") == 0);

  dtgOtaFormatHttpGetError(404, buf, sizeof(buf));
  assert(strcmp(buf, "http_status_404") == 0);

  dtgOtaFormatHttpGetError(200, buf, sizeof(buf));
  assert(strcmp(buf, "http_status_200") == 0);

  dtgOtaFormatHttpGetError(-99, buf, sizeof(buf));
  assert(strcmp(buf, "http_client_-99") == 0);

  std::puts("ota_http_error_test OK");
  return 0;
}
