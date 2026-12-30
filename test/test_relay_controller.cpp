#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <iostream>

#include "relay_controller.hpp"

namespace {

class MockRelayHal final : public relay::IRelayHal {
 public:
  void writeChannel(std::size_t channel, bool active) override {
    assert(channel < relay::config::kChannelCount);
    pinActive[channel] = active;
    ++writeCalls[channel];
  }

  bool startOneShotTimer(std::size_t channel, std::uint32_t durationMs) override {
    assert(channel < relay::config::kChannelCount);
    if (failNextTimerStart) {
      failNextTimerStart = false;
      return false;
    }
    timerRunning[channel] = true;
    lastTimerDurationMs[channel] = durationMs;
    return true;
  }

  void stopTimer(std::size_t channel) override {
    assert(channel < relay::config::kChannelCount);
    timerRunning[channel] = false;
    ++stopCalls[channel];
  }

  std::array<bool, relay::config::kChannelCount> pinActive{};
  std::array<bool, relay::config::kChannelCount> timerRunning{};
  std::array<std::uint32_t, relay::config::kChannelCount> lastTimerDurationMs{};
  std::array<std::uint32_t, relay::config::kChannelCount> writeCalls{};
  std::array<std::uint32_t, relay::config::kChannelCount> stopCalls{};
  bool failNextTimerStart = false;
};

void testInitialState() {
  MockRelayHal hal;
  relay::RelayController ctrl(hal);
  ctrl.init();

  assert(ctrl.activeMask() == 0U);
  for (std::size_t i = 0; i < relay::config::kChannelCount; ++i) {
    assert(!ctrl.isActive(i));
    assert(!hal.pinActive[i]);
    assert(ctrl.triggerCount(i) == 0U);
  }
}

void testTriggerAndTimeoutLifecycle() {
  MockRelayHal hal;
  relay::RelayController ctrl(hal);
  ctrl.init();

  const auto res = ctrl.trigger(0, 500);
  assert(res == relay::TriggerResult::Triggered);
  assert(ctrl.isActive(0));
  assert(hal.pinActive[0]);
  assert(hal.timerRunning[0]);
  assert(hal.lastTimerDurationMs[0] == 500U);
  assert(ctrl.activeMask() == 0b0001U);
  assert(ctrl.triggerCount(0) == 1U);

  // Re-triggering while active must be rejected without double-triggering.
  assert(ctrl.trigger(0, 500) == relay::TriggerResult::AlreadyActive);
  assert(ctrl.triggerCount(0) == 1U);

  // Timer expiration deactivates channel cleanly.
  assert(ctrl.onPulseTimeout(0));
  assert(!ctrl.isActive(0));
  assert(!hal.pinActive[0]);
  assert(ctrl.activeMask() == 0U);
}

void testConcurrentMultiChannelPulses() {
  MockRelayHal hal;
  relay::RelayController ctrl(hal);
  ctrl.init();

  assert(ctrl.trigger(0, 300) == relay::TriggerResult::Triggered);
  assert(ctrl.trigger(2, 750) == relay::TriggerResult::Triggered);

  assert(ctrl.activeMask() == 0b0101U);
  assert(hal.pinActive[0] && !hal.pinActive[1] && hal.pinActive[2] && !hal.pinActive[3]);

  assert(ctrl.onPulseTimeout(0));
  assert(ctrl.activeMask() == 0b0100U);

  assert(ctrl.onPulseTimeout(2));
  assert(ctrl.activeMask() == 0U);
}

void testInputValidation() {
  MockRelayHal hal;
  relay::RelayController ctrl(hal);
  ctrl.init();

  assert(ctrl.trigger(4, 500) == relay::TriggerResult::InvalidChannel);
  assert(ctrl.trigger(0, relay::config::kMinPulseMs - 1) ==
         relay::TriggerResult::InvalidDuration);
  assert(ctrl.trigger(0, relay::config::kMaxPulseMs + 1) ==
         relay::TriggerResult::InvalidDuration);
  assert(!ctrl.onPulseTimeout(99));
  assert(ctrl.activeMask() == 0U);
}

void testFailSafeOnTimerError() {
  MockRelayHal hal;
  relay::RelayController ctrl(hal);
  ctrl.init();

  hal.failNextTimerStart = true;
  assert(ctrl.trigger(1, 500) == relay::TriggerResult::TimerError);
  // Relay must be rolled back to OFF so it never stays latched ON.
  assert(!ctrl.isActive(1));
  assert(!hal.pinActive[1]);
  assert(ctrl.triggerCount(1) == 0U);
  assert(ctrl.activeMask() == 0U);
}

void testEmergencyStopAll() {
  MockRelayHal hal;
  relay::RelayController ctrl(hal);
  ctrl.init();

  assert(ctrl.trigger(0, 1000) == relay::TriggerResult::Triggered);
  assert(ctrl.trigger(3, 2000) == relay::TriggerResult::Triggered);
  assert(ctrl.activeMask() == 0b1001U);

  ctrl.emergencyStopAll();
  assert(ctrl.activeMask() == 0U);
  for (std::size_t i = 0; i < relay::config::kChannelCount; ++i) {
    assert(!ctrl.isActive(i));
    assert(!hal.pinActive[i]);
    assert(!hal.timerRunning[i]);
  }
}

}  // namespace

int main() {
  testInitialState();
  testTriggerAndTimeoutLifecycle();
  testConcurrentMultiChannelPulses();
  testInputValidation();
  testFailSafeOnTimerError();
  testEmergencyStopAll();
  std::cout << "[PASS] All RelayController unit tests passed (6/6)\n";
  return 0;
}
