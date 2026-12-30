#pragma once

#include <cstddef>
#include <cstdint>

#if __has_include("secrets.h")
#include "secrets.h"
#endif

#ifndef WIFI_AP_SSID
#define WIFI_AP_SSID "ESP32_RELAY_AP"
#endif

#ifndef WIFI_AP_PASSWORD
#define WIFI_AP_PASSWORD "ChangeMe123!"
#endif

#ifdef ESP_PLATFORM
#include <driver/gpio.h>
#endif

namespace relay {
namespace config {

constexpr std::size_t kChannelCount = 4;

constexpr std::uint32_t kDefaultPulseMs = 500;
constexpr std::uint32_t kMinPulseMs = 50;
constexpr std::uint32_t kMaxPulseMs = 10000;

// Standard 4-channel optocoupler relay modules are active-LOW.
constexpr bool kActiveLow = true;

constexpr std::uint16_t kHttpPort = 80;
constexpr std::uint32_t kWdtTimeoutSec = 5;
constexpr std::uint32_t kMutexTimeoutMs = 50;

constexpr const char* kWifiApSsid = WIFI_AP_SSID;
constexpr const char* kWifiApPassword = WIFI_AP_PASSWORD;

#ifdef ESP_PLATFORM
constexpr gpio_num_t kRelayPins[kChannelCount] = {
    GPIO_NUM_16,
    GPIO_NUM_17,
    GPIO_NUM_18,
    GPIO_NUM_19,
};
#endif

}  // namespace config
}  // namespace relay
