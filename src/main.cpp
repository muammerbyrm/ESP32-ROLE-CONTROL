#include <Arduino.h>
#include <WebServer.h>
#include <WiFi.h>
#include <driver/gpio.h>
#include <esp_idf_version.h>
#include <esp_task_wdt.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/timers.h>

#include <array>
#include <cstdio>
#include <cstdlib>

#include "config.hpp"
#include "relay_controller.hpp"
#include "web_ui.hpp"

namespace {

class ScopedMutex {
 public:
  ScopedMutex(SemaphoreHandle_t mutex, TickType_t timeoutTicks)
      : mutex_(mutex), locked_(mutex != nullptr && xSemaphoreTake(mutex, timeoutTicks) == pdTRUE) {}
  ~ScopedMutex() {
    if (locked_) {
      xSemaphoreGive(mutex_);
    }
  }
  ScopedMutex(const ScopedMutex&) = delete;
  ScopedMutex& operator=(const ScopedMutex&) = delete;

  bool locked() const { return locked_; }

 private:
  SemaphoreHandle_t mutex_;
  bool locked_;
};

class Esp32RelayHal final : public relay::IRelayHal {
 public:
  bool initHardware(TimerCallbackFunction_t timerCallback) {
    for (std::size_t i = 0; i < relay::config::kChannelCount; ++i) {
      const gpio_num_t pin = relay::config::kRelayPins[i];

      // Pre-load inactive output level BEFORE enabling output driver
      // to prevent active-LOW power-on relay glitches.
      gpio_set_level(pin, relay::config::kActiveLow ? 1 : 0);

      gpio_config_t ioConf{};
      ioConf.pin_bit_mask = (1ULL << static_cast<std::uint64_t>(pin));
      ioConf.mode = GPIO_MODE_OUTPUT;
      ioConf.pull_up_en = GPIO_PULLUP_DISABLE;
      ioConf.pull_down_en = GPIO_PULLDOWN_DISABLE;
      ioConf.intr_type = GPIO_INTR_DISABLE;
      gpio_config(&ioConf);

      char timerName[16];
      std::snprintf(timerName, sizeof(timerName), "relay_ch%u", static_cast<unsigned>(i + 1));

      timers_[i] = xTimerCreate(
          timerName,
          pdMS_TO_TICKS(relay::config::kDefaultPulseMs),
          pdFALSE,  // one-shot timer
          reinterpret_cast<void*>(static_cast<std::uintptr_t>(i)),
          timerCallback);

      if (timers_[i] == nullptr) {
        return false;
      }
    }
    return true;
  }

  void writeChannel(std::size_t channel, bool active) override {
    if (channel >= relay::config::kChannelCount) {
      return;
    }
    const int level = relay::config::kActiveLow ? (active ? 0 : 1) : (active ? 1 : 0);
    gpio_set_level(relay::config::kRelayPins[channel], level);
  }

  bool startOneShotTimer(std::size_t channel, std::uint32_t durationMs) override {
    if (channel >= relay::config::kChannelCount || timers_[channel] == nullptr) {
      return false;
    }
    TickType_t ticks = pdMS_TO_TICKS(durationMs);
    if (ticks == 0) {
      ticks = 1;
    }
    // xTimerChangePeriod updates the period and starts a dormant one-shot timer.
    return xTimerChangePeriod(timers_[channel], ticks, pdMS_TO_TICKS(10)) == pdPASS;
  }

  void stopTimer(std::size_t channel) override {
    if (channel >= relay::config::kChannelCount || timers_[channel] == nullptr) {
      return;
    }
    xTimerStop(timers_[channel], pdMS_TO_TICKS(10));
  }

 private:
  std::array<TimerHandle_t, relay::config::kChannelCount> timers_{};
};

Esp32RelayHal gHal;
relay::RelayController gController(gHal);
SemaphoreHandle_t gStateMutex = nullptr;
WebServer gServer(relay::config::kHttpPort);

// Runs in FreeRTOS Timer Service Task ("Tmr Svc") context.
void onRelayTimerExpired(TimerHandle_t timer) {
  const auto channel =
      static_cast<std::size_t>(reinterpret_cast<std::uintptr_t>(pvTimerGetTimerID(timer)));
  ScopedMutex lock(gStateMutex, pdMS_TO_TICKS(relay::config::kMutexTimeoutMs));
  if (lock.locked()) {
    gController.onPulseTimeout(channel);
  } else {
    // Fail-safe fallback: never leave relay energized even if mutex times out.
    gHal.writeChannel(channel, false);
  }
}

std::uint32_t parsePulseArgMs() {
  if (!gServer.hasArg("ms")) {
    return relay::config::kDefaultPulseMs;
  }
  const String raw = gServer.arg("ms");
  char* endPtr = nullptr;
  const unsigned long parsed = std::strtoul(raw.c_str(), &endPtr, 10);
  if (endPtr == raw.c_str() || *endPtr != '\0') {
    return 0;  // Rejected by RelayController::trigger as InvalidDuration
  }
  return static_cast<std::uint32_t>(parsed);
}

void handleRoot() {
  gServer.send_P(200, "text/html; charset=utf-8", relay::web::kWebUiHtml);
}

void handleStatus() {
  std::array<bool, relay::config::kChannelCount> active{};
  std::array<std::uint32_t, relay::config::kChannelCount> triggers{};
  std::uint8_t mask = 0;

  {
    ScopedMutex lock(gStateMutex, pdMS_TO_TICKS(relay::config::kMutexTimeoutMs));
    if (!lock.locked()) {
      gServer.send(503, "application/json", "{\"status\":\"busy\"}");
      return;
    }
    mask = gController.activeMask();
    for (std::size_t i = 0; i < relay::config::kChannelCount; ++i) {
      active[i] = gController.isActive(i);
      triggers[i] = gController.triggerCount(i);
    }
  }

  char json[384];
  int offset = std::snprintf(
      json, sizeof(json),
      "{\"uptime_ms\":%lu,\"active_mask\":%u,\"channels\":[",
      static_cast<unsigned long>(millis()),
      static_cast<unsigned>(mask));

  for (std::size_t i = 0; i < relay::config::kChannelCount && offset > 0 &&
                          static_cast<std::size_t>(offset) < sizeof(json);
       ++i) {
    offset += std::snprintf(
        json + offset, sizeof(json) - static_cast<std::size_t>(offset),
        "%s{\"id\":%u,\"active\":%s,\"triggers\":%lu}",
        (i == 0) ? "" : ",",
        static_cast<unsigned>(i + 1),
        active[i] ? "true" : "false",
        static_cast<unsigned long>(triggers[i]));
  }
  if (offset > 0 && static_cast<std::size_t>(offset) < sizeof(json)) {
    std::snprintf(json + offset, sizeof(json) - static_cast<std::size_t>(offset), "]}");
  }

  gServer.send(200, "application/json", json);
}

void handleTrigger(std::size_t channel) {
  const std::uint32_t pulseMs = parsePulseArgMs();
  relay::TriggerResult result = relay::TriggerResult::TimerError;

  {
    ScopedMutex lock(gStateMutex, pdMS_TO_TICKS(relay::config::kMutexTimeoutMs));
    if (!lock.locked()) {
      gServer.send(503, "application/json", "{\"status\":\"busy\"}");
      return;
    }
    result = gController.trigger(channel, pulseMs);
  }

  char json[96];
  switch (result) {
    case relay::TriggerResult::Triggered:
      std::snprintf(json, sizeof(json), "{\"status\":\"triggered\",\"channel\":%u,\"pulse_ms\":%lu}",
                    static_cast<unsigned>(channel + 1), static_cast<unsigned long>(pulseMs));
      gServer.send(200, "application/json", json);
      break;
    case relay::TriggerResult::AlreadyActive:
      std::snprintf(json, sizeof(json), "{\"status\":\"already_active\",\"channel\":%u}",
                    static_cast<unsigned>(channel + 1));
      gServer.send(409, "application/json", json);
      break;
    case relay::TriggerResult::InvalidDuration:
      gServer.send(400, "application/json", "{\"status\":\"invalid_pulse_ms\"}");
      break;
    case relay::TriggerResult::InvalidChannel:
      gServer.send(404, "application/json", "{\"status\":\"invalid_channel\"}");
      break;
    case relay::TriggerResult::TimerError:
      gServer.send(500, "application/json", "{\"status\":\"timer_error\"}");
      break;
  }
}

void handleEmergencyStop() {
  ScopedMutex lock(gStateMutex, pdMS_TO_TICKS(relay::config::kMutexTimeoutMs));
  if (!lock.locked()) {
    // Emergency stop bypasses mutex contention as a safety fallback.
    for (std::size_t i = 0; i < relay::config::kChannelCount; ++i) {
      gHal.stopTimer(i);
      gHal.writeChannel(i, false);
    }
  } else {
    gController.emergencyStopAll();
  }
  gServer.send(200, "application/json", "{\"status\":\"stopped\"}");
}

void initWatchdog() {
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 0, 0)
  esp_task_wdt_config_t wdtCfg{};
  wdtCfg.timeout_ms = relay::config::kWdtTimeoutSec * 1000U;
  wdtCfg.idle_core_mask = 0;
  wdtCfg.trigger_panic = true;
  esp_task_wdt_reconfigure(&wdtCfg);
#else
  esp_task_wdt_init(relay::config::kWdtTimeoutSec, true);
#endif
  esp_task_wdt_add(nullptr);
}

}  // namespace

void setup() {
  Serial.begin(115200);

  gStateMutex = xSemaphoreCreateMutex();
  if (gStateMutex == nullptr || !gHal.initHardware(onRelayTimerExpired)) {
    Serial.println("[FATAL] Failed to initialize RTOS primitives or GPIO HAL");
    return;
  }

  gController.init();

  WiFi.mode(WIFI_AP);
  const bool apOk = WiFi.softAP(relay::config::kWifiApSsid, relay::config::kWifiApPassword);
  Serial.printf("[WiFi] AP %s | SSID=%s | IP=%s\n",
                apOk ? "started" : "FAILED",
                relay::config::kWifiApSsid,
                WiFi.softAPIP().toString().c_str());

  gServer.on("/", HTTP_GET, handleRoot);
  gServer.on("/api/status", HTTP_GET, handleStatus);
  gServer.on("/api/stop", HTTP_POST, handleEmergencyStop);

  gServer.on("/api/relay/1", HTTP_POST, []() { handleTrigger(0); });
  gServer.on("/api/relay/2", HTTP_POST, []() { handleTrigger(1); });
  gServer.on("/api/relay/3", HTTP_POST, []() { handleTrigger(2); });
  gServer.on("/api/relay/4", HTTP_POST, []() { handleTrigger(3); });

  gServer.begin();
  initWatchdog();
  Serial.println("[SYS] HTTP server & Task Watchdog active");
}

void loop() {
  gServer.handleClient();
  esp_task_wdt_reset();
  vTaskDelay(pdMS_TO_TICKS(1));
}
