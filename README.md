# ESP32 Relay Controller (FreeRTOS / PlatformIO)

[![CI](https://github.com/muammerbyrm/ESP32-ROLE-CONTROL/actions/workflows/ci.yml/badge.svg)](https://github.com/muammerbyrm/ESP32-ROLE-CONTROL/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)

Non-blocking 4-channel momentary (button-like) relay controller firmware for **ESP32**, built with **PlatformIO**, **FreeRTOS software timers**, and a hardware-abstracted C++17 architecture with host unit tests and GitHub Actions CI.

Designed for garage doors, intercom/bell triggers, and temporary switching loads where multiple channels must pulse independently without blocking the Wi-Fi stack or HTTP server.

---

## Engineering Highlights

- **Non-blocking FreeRTOS One-Shot Timers:** Replaces blocking `delay()` calls with independent per-channel FreeRTOS timers (`xTimerCreate` / `xTimerChangePeriod`), allowing concurrent multi-channel triggering without freezing HTTP handling.
- **Thread-Safe State Synchronization:** Guards shared channel state with a FreeRTOS mutex (`ScopedMutex` RAII wrapper) across the HTTP `loopTask` and FreeRTOS Timer Service (`Tmr Svc`) contexts, with a fail-safe hardware OFF fallback on mutex/timer failure.
- **Glitch-Free Active-LOW GPIO Init:** Uses ESP-IDF `driver/gpio.h` to pre-load the inactive logic level (`HIGH`) *before* configuring pins as outputs, preventing unwanted power-on relay chatter.
- **Zero Heap Fragmentation on Web UI:** Serves the HTML/JS interface directly from Flash (`PROGMEM` raw string literal via `send_P`) and formats JSON responses into stack-allocated buffers via `snprintf`.
- **Hardware Watchdog & Emergency Stop:** Enables the ESP32 Task Watchdog Timer (`esp_task_wdt`) and provides a dedicated `POST /api/stop` fail-safe endpoint that immediately de-energizes all relays.
- **Testable HAL Separation:** Decouples core state/validation logic (`RelayController`) from ESP32 registers via `IRelayHal`, enabling fast host-side C++17 unit testing in CI alongside full PlatformIO ESP32 builds.

---

## Architecture

```mermaid
flowchart LR
    Client["Web Browser / HTTP Client"] -->|"GET /api/status · POST /api/relay/{1..4} · POST /api/stop"| Server["ESP32 WebServer (loopTask)"]
    Server -->|"RAII ScopedMutex"| Ctrl["RelayController (Hardware-Agnostic C++17)"]
    Timers["FreeRTOS One-Shot Timers (Tmr Svc)"] -->|"onPulseTimeout(ch) via ScopedMutex"| Ctrl
    Ctrl -->|"IRelayHal"| HAL["Esp32RelayHal (driver/gpio.h + FreeRTOS)"]
    HAL -->|"Active-LOW GPIO 16-19"| Relays["4-Channel Relay Module"]
    WDT["ESP32 Task Watchdog (5s)"] -.->|"Monitors"| Server
```

---

## Hardware & Wiring

### Components
- ESP32 development board (`esp32dev`)
- 4-channel optocoupler relay module (**active-LOW**)
- External 5V power supply (min. 1–2A) powering both the relay module and ESP32 in parallel with a **common GND**

### GPIO Pinout

| ESP32 GPIO | Relay Channel | Logic |
|---|---|---|
| `GPIO 16` | `IN1` (Relay 1) | Active-LOW (`0` = Energized, `1` = Idle) |
| `GPIO 17` | `IN2` (Relay 2) | Active-LOW |
| `GPIO 18` | `IN3` (Relay 3) | Active-LOW |
| `GPIO 19` | `IN4` (Relay 4) | Active-LOW |

> **Power Note:** Do not power a 4-channel relay coil bank solely from the ESP32 onboard 3.3V regulator. Use an external 5V rail and tie all GND lines together.

---

## REST API

Once booted, the ESP32 starts a standalone Wi-Fi Access Point (default IP: `192.168.4.1`).

| Method | Endpoint | Description | Responses |
|---|---|---|---|
| `GET` | `/` | Serves the Flash-resident responsive dark Web UI | `200 text/html` |
| `GET` | `/api/status` | Returns uptime, active bitmask, and per-channel state/counters | `200 application/json` |
| `POST` | `/api/relay/{1..4}?ms=500` | Triggers a non-blocking momentary pulse (`50`–`10000` ms) | `200`, `400`, `409` (already active), `500` |
| `POST` | `/api/stop` | Emergency stop — cancels all timers and forces all channels OFF | `200 application/json` |

---

## Build, Flash & Test

### 1. Optional Local Wi-Fi Credentials
Copy the example header so your personal SSID/password remain git-ignored:

```bash
cp include/secrets.example.h include/secrets.h
```

Edit `include/secrets.h` as needed. If omitted, the firmware falls back to the defaults in `include/config.hpp`.

### 2. Build & Flash Firmware (PlatformIO)

```bash
pio run -e esp32dev
pio run -e esp32dev --target upload
pio device monitor -b 115200
```

### 3. Run Host Unit Tests (No Hardware Required)

```bash
g++ -std=c++17 -Wall -Wextra -Werror -Iinclude \
  src/relay_controller.cpp test/test_relay_controller.cpp \
  -o test_relay_controller
./test_relay_controller
```

---

## Project Structure

```text
.
├── .github/workflows/ci.yml      # Host unit tests + PlatformIO ESP32 firmware CI
├── include/
│   ├── config.hpp                # Pins, pulse bounds, WDT & AP defaults
│   ├── relay_controller.hpp      # Hardware-agnostic controller & IRelayHal interface
│   ├── secrets.example.h         # Template for local git-ignored Wi-Fi credentials
│   └── web_ui.hpp                # PROGMEM Flash-resident HTML/JS UI
├── src/
│   ├── main.cpp                  # ESP32 HAL, FreeRTOS timers, Mutex, WDT, HTTP API
│   └── relay_controller.cpp      # RelayController implementation
├── test/
│   └── test_relay_controller.cpp # Host unit tests with MockRelayHal
├── platformio.ini                # PlatformIO build config (espressif32@6.9.0)
└── LICENSE                       # MIT License
```

---

## License

Released under the [MIT License](LICENSE).
