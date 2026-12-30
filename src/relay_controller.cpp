#include "relay_controller.hpp"

namespace relay {

RelayController::RelayController(IRelayHal& hal) : hal_(hal) {}

void RelayController::init() {
  for (std::size_t i = 0; i < config::kChannelCount; ++i) {
    hal_.stopTimer(i);
    hal_.writeChannel(i, false);
    channels_[i] = ChannelState{};
  }
}

TriggerResult RelayController::trigger(std::size_t channel, std::uint32_t pulseMs) {
  if (channel >= config::kChannelCount) {
    return TriggerResult::InvalidChannel;
  }
  if (pulseMs < config::kMinPulseMs || pulseMs > config::kMaxPulseMs) {
    return TriggerResult::InvalidDuration;
  }
  if (channels_[channel].active) {
    return TriggerResult::AlreadyActive;
  }

  channels_[channel].active = true;
  channels_[channel].lastPulseMs = pulseMs;
  hal_.writeChannel(channel, true);

  if (!hal_.startOneShotTimer(channel, pulseMs)) {
    // Fail-safe rollback: never leave a relay latched ON if the timer cannot arm.
    hal_.writeChannel(channel, false);
    channels_[channel].active = false;
    return TriggerResult::TimerError;
  }

  ++channels_[channel].triggerCount;
  return TriggerResult::Triggered;
}

bool RelayController::onPulseTimeout(std::size_t channel) {
  if (channel >= config::kChannelCount) {
    return false;
  }
  channels_[channel].active = false;
  hal_.writeChannel(channel, false);
  return true;
}

void RelayController::emergencyStopAll() {
  for (std::size_t i = 0; i < config::kChannelCount; ++i) {
    hal_.stopTimer(i);
    channels_[i].active = false;
    hal_.writeChannel(i, false);
  }
}

bool RelayController::isActive(std::size_t channel) const {
  if (channel >= config::kChannelCount) {
    return false;
  }
  return channels_[channel].active;
}

std::uint32_t RelayController::triggerCount(std::size_t channel) const {
  if (channel >= config::kChannelCount) {
    return 0;
  }
  return channels_[channel].triggerCount;
}

std::uint32_t RelayController::lastPulseMs(std::size_t channel) const {
  if (channel >= config::kChannelCount) {
    return 0;
  }
  return channels_[channel].lastPulseMs;
}

std::uint8_t RelayController::activeMask() const {
  std::uint8_t mask = 0;
  for (std::size_t i = 0; i < config::kChannelCount; ++i) {
    if (channels_[i].active) {
      mask |= static_cast<std::uint8_t>(1U << i);
    }
  }
  return mask;
}

}  // namespace relay
