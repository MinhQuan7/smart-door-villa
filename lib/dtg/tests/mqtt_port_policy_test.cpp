/**
 * Host self-check for dtg_mqtt_port_policy.h
 * g++ -std=c++17 -I../src -o mqtt_port_policy_test mqtt_port_policy_test.cpp
 */
#include <cassert>
#include <cstdint>
#include <cstdio>

#include "../src/dtg_mqtt_port_policy.h"

static const uint16_t kPrimary = 8883;
static const uint16_t kAlt = 443;
static const uint16_t kPlain = 1883;

int main()
{
  uint8_t streak = 0;
  uint16_t port = kPrimary;

  // First failure stays on the current TLS port.
  port = dtgMqttPortAfterAttempt(port, kPrimary, kAlt, true, false, &streak);
  assert(port == kPrimary);
  assert(streak == 1);

  // Second consecutive failure swaps to the alt TLS port. Never 1883.
  port = dtgMqttPortAfterAttempt(port, kPrimary, kAlt, true, false, &streak);
  assert(port == kAlt);
  assert(port != kPlain);
  assert(streak == 0);

  // Success keeps the working port.
  port = dtgMqttPortAfterAttempt(port, kPrimary, kAlt, true, true, &streak);
  assert(port == kAlt);
  assert(streak == 0);

  // Two failures on alt swap back to primary TLS.
  port = dtgMqttPortAfterAttempt(port, kPrimary, kAlt, true, false, &streak);
  port = dtgMqttPortAfterAttempt(port, kPrimary, kAlt, true, false, &streak);
  assert(port == kPrimary);
  assert(port != kPlain);

  // alt=0 disables swap.
  streak = 0;
  port = kPrimary;
  port = dtgMqttPortAfterAttempt(port, kPrimary, 0, true, false, &streak);
  port = dtgMqttPortAfterAttempt(port, kPrimary, 0, true, false, &streak);
  assert(port == kPrimary);

  // Custom endpoint / plain MQTT: swapEnabled false.
  streak = 0;
  port = kPrimary;
  port = dtgMqttPortAfterAttempt(port, kPrimary, kAlt, false, false, &streak);
  port = dtgMqttPortAfterAttempt(port, kPrimary, kAlt, false, false, &streak);
  assert(port == kPrimary);

  streak = 0;
  port = kPlain;
  for (int i = 0; i < 6; ++i)
    port = dtgMqttPortAfterAttempt(port, kPrimary, kAlt, false, false, &streak);
  assert(port == kPlain);

  // Security invariant: enabled TLS swap never yields the plain MQTT port.
  streak = 0;
  port = kPrimary;
  for (int i = 0; i < 20; ++i)
  {
    port = dtgMqttPortAfterAttempt(port, kPrimary, kAlt, true, false, &streak);
    assert(port == kPrimary || port == kAlt);
    assert(port != kPlain);
  }

  // Null streak is a no-op.
  assert(dtgMqttPortAfterAttempt(kPrimary, kPrimary, kAlt, true, false, nullptr) == kPrimary);

  std::puts("mqtt_port_policy_test ok");
  return 0;
}
