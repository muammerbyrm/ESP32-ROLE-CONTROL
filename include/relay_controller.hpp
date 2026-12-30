#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "config.hpp"

namespace relay {

enum class TriggerResult : std::uint8_t {
  Triggered,
  AlreadyActive,
  InvalidChannel,
  InvalidDuration,
  TimerError,
};

// Hardware Abstraction Layer for GPIO control and non-blocking one-shot timers.
class IRelayHal {
 public:
  virtual ~IRelayHal() = default;
  virtual void writeChannel(std::size_t channel, bool active) = 0;
  virtual bool startOneShotTimer(std::size_t channel, std::uint32_t durationMs) = 0;
  virtual void stopTimer(std::size_t channel) = 0;
};

struct ChannelState {
  bool active = false;
  std::uint32_t triggerCount = 0;
  std::uint32_t lastPulseMs = 0;
};

// Hardware-agnostic, non-blocking momentary relay controller.
// Uses static fixed-size storage (zero dynamic heap allocation).
class RelayController {
 public:
  explicit RelayController(IRelayHal& hal);

  // Drives all relay channels to safe OFF state and clears runtime state.
  void init();

  // Activates a channel and arms its one-shot timer. Fails safe if timer fails.
  TriggerResult trigger(std::size_t channel,
                        std::uint32_t pulseMs = config::kDefaultPulseMs);

  // Called by the one-shot timer callback when a channel pulse expires.
  bool onPulseTimeout(std::size_t channel);

  // Immediately stops all timers and forces every channel OFF.
  void emergencyStopAll();

  bool isActive(std::size_t channel) const;
  std::uint32_t triggerCount(std::size_t channel) const;
  std::uint32_t lastPulseMs(std::size_t channel) const;
  std::uint8_t activeMask() const;
  static constexpr std::size_t channelCount() { return config::kChannelCount; }

 private:
  IRelayHal& hal_;
  std::array<ChannelState, config::kChannelCount> channels_{};
};

}  // namespace relay
