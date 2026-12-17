/**
 * @file dtg_mqtt_port_policy.h
 * @brief TLS MQTT port failover (8883 <-> alt). Never selects a plain port.
 *
 * Host-testable: no Arduino headers.
 */
#pragma once

#include <stdint.h>

/** After this many consecutive failures, swap primary and alt TLS ports. */
#ifndef DTG_MQTT_PORT_SWAP_AFTER
#define DTG_MQTT_PORT_SWAP_AFTER 2
#endif

/**
 * Next TLS port after a connect result.
 * swapEnabled false (plain MQTT, custom broker, or alt==0) keeps currentPort.
 * On success, failStreak is cleared and the working port is kept.
 */
static inline uint16_t dtgMqttPortAfterAttempt(uint16_t currentPort, uint16_t primaryPort,
                                               uint16_t altPort, bool swapEnabled, bool success,
                                               uint8_t *failStreak)
{
  if (!failStreak)
    return currentPort;
  if (success)
  {
    *failStreak = 0;
    return currentPort;
  }
  if (*failStreak < 255)
    (*failStreak)++;
  if (!swapEnabled || altPort == 0 || *failStreak < DTG_MQTT_PORT_SWAP_AFTER)
    return currentPort;
  *failStreak = 0;
  if (currentPort == primaryPort)
    return altPort;
  if (currentPort == altPort)
    return primaryPort;
  return currentPort;
}
