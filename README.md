# MeshCore — Unified Multi-Transport & Web Client Fork

This fork of [meshcore-dev/MeshCore](https://github.com/meshcore-dev/MeshCore) adds **unified single-firmware companion builds** (simultaneous BLE, Wi-Fi TCP, USB Serial, and an embedded HTTP/WebSocket web client) along with ESP32-S3 Wi-Fi/BLE coexistence, keepalive/recovery, and fast USB boot improvements.

## ✨ New Features Added in This Fork

### 1. Unified Companion Firmware (BLE + TCP + USB + Web)
Instead of flashing separate `_ble`, `_wifi`, and `_usb` firmwares, new unified PlatformIO targets run all supported transports simultaneously:

| PlatformIO Target | Board | Transports Included |
| --- | --- | --- |
| `Heltec_v3_companion_radio` | Heltec WiFi LoRa 32 V3 (ESP32-S3) | **BLE + Wi-Fi TCP (`:5000`) + HTTP/WebSocket (`:80`) + USB Serial** + mDNS |
| `ThinkNode_M1_companion_radio` | Elecrow ThinkNode M1 (nRF52840) | **BLE + USB Serial** *(nRF52840 has no Wi-Fi hardware)* |

- **Clean multi-interface routing** (`src/helpers/MultiSerialInterface.h`):
  - Synchronous command replies (`< 0x80`) route back only to the requesting interface (keeping contact sync streams and `isWriteBusy()` pacing bound to the requester).
  - Asynchronous push notifications (`>= 0x80`) broadcast to all enabled and connected transports.
  - Round-robin polling prevents any single interface from starving others, and `loop()` hooks drain TX queues and maintain connection/advertising state across all interfaces.
- **USB coexistence & BLE PIN visibility** (`src/helpers/ArduinoSerialInterface.*`, `src/helpers/ui/companion-new/UITask.cpp`):
  - When USB coexists with BLE/Wi-Fi, USB reports connected only after receiving a valid companion frame (with native USB CDC disconnect detection on nRF52/RP2040/ESP32-CDC), so idle USB does not mask the BLE PIN or receive unsolicited binary frame spam.
  - The active BLE PIN is also displayed on the device's Bluetooth UI screen so you can pair over BLE even while USB or TCP is connected.
  - Serial debug macros (`MESH_DEBUG`, `BLE_DEBUG_LOGGING`, `WIFI_DEBUG_LOGGING`, `ETHERNET_DEBUG_LOGGING`) are automatically guarded when `ENABLE_USB_INTERFACE` is enabled so logs never corrupt framed USB traffic.

### 2. Self-Hosted Browser Companion Client (HTTP + WebSocket)
On `Heltec_v3_companion_radio`, the node hosts a standalone companion web app directly from flash (`PROGMEM`, ~10 KB gzipped, zero RAM copy) over HTTP port `80` with a binary WebSocket transport on `/ws` (`src/helpers/wifi/SerialWebSocketInterface.*`, `src/helpers/wifi/web/index.html`):

- **Access**: Open `http://<node-ip>/` or `http://meshcore_<nodename>.local/` in any desktop or mobile browser on your local network (no PIN/password gate).
- **Channels**: View configured channels, send/receive messages with sender/SNR/hop metadata, unread badges, add `#hashtag` channels (with pure-JS SHA-256 key derivation that works over plain HTTP) or custom 16-byte hex PSK channels, and leave/remove channels.
- **Contacts & DMs**: Searchable contact list with type and hop badges, live updates on adverts/path updates, direct messaging with delivery confirmation badges (`✓` / `✓✓` + RTT), Reset Path, and Remove Contact.
- **Extras**: Automatic clock sync on connect, battery voltage and radio parameter display, Flood Advert & Sync buttons, mobile-responsive drawer layout, automatic WebSocket reconnect, and per-node `localStorage` chat history.

### 3. ESP32-S3 Wi-Fi / BLE Coexistence & Zombie-Link Recovery
- **Single non-conflicting Wi-Fi reconnect loop** (`examples/companion_radio/main.cpp`): Replaces competing `WiFi.setAutoReconnect(true)` + `WiFi.disconnect(); WiFi.reconnect();` calls with a clean STA reconnect state machine, explicit `WIFI_STA` mode, and `WiFi.persistent(false)`.
- **Gratuitous ARP + gateway ICMP keepalive watchdog**: Every 10 seconds while connected, posts a thread-safe gratuitous ARP and non-blocking ICMP Echo Request to the default gateway to prevent AP/router ARP timeouts under `WIFI_PS_MIN_MODEM`. If 3 consecutive gateway probes go unanswered while `WL_CONNECTED` (zombie link), it drops stale TCP/WS clients and resets the Wi-Fi STA driver cleanly.
- **2.4 GHz coexistence tuning**: `Heltec_v3_companion_radio` runs at `160 MHz` (`ESP32_CPU_FREQ=160`), sets `WiFi.setSleep(WIFI_PS_MIN_MODEM)` + `esp_coex_preference_set(ESP_COEX_PREFER_WIFI)`, and tunes BLE advertising to 100–150 ms when Wi-Fi is enabled.
- **TCP reliability** (`src/helpers/wifi/SerialWifiInterface.*`): Enables `TCP_NODELAY`, expands TX queue to 16 frames with `isWriteBusy()` backpressure, closes broken sockets on failed writes or Wi-Fi drop, and fixes an infinite-loop bug when skipping invalid frames on a closed socket.
- **Diagnostics**: `get wifi.status` on ESP32 reports RSSI and free heap (e.g. `> connected (rssi=-62, heap=25KB)`).

### 4. Fast USB Boot Responsiveness
- Added a busy-hook to GPS auto-detection (`src/helpers/sensors/NmeaGpsDriver.h`, `examples/companion_radio/main.cpp`) so `the_mesh.loop()` and `interface_manager.loop()` keep servicing USB/BLE/Wi-Fi during the 5-second GPS probe on boards without an attached GPS (cutting Heltec V3 post-reset USB response time from ~6.5s down to ~1.5s).

### 🛠️ Building, Flashing & Wi-Fi Setup

```bash
# Build unified firmwares
pio run -e Heltec_v3_companion_radio
pio run -e ThinkNode_M1_companion_radio

# Flash directly via PlatformIO
pio run -e Heltec_v3_companion_radio -t upload
pio run -e ThinkNode_M1_companion_radio -t upload

# Or package release binaries via build.sh
FIRMWARE_VERSION=v1.19.0 sh build.sh build-firmware Heltec_v3_companion_radio ThinkNode_M1_companion_radio

# Run unit tests (includes multi-interface & USB coexistence tests)
pio test -e native
```

To enable Wi-Fi TCP (`:5000`) and the hosted Web Client (`:80`) on **Heltec V3**, configure Wi-Fi via companion CLI over BLE or USB and reboot:

```text
set wifi.ssid <your_ssid>
set wifi.pwd <your_password>
set wifi.enabled 1
reboot
```

> **Note (Heltec V3 USB on Android):** Many Heltec V3 boards omit `5.1 kΩ` USB-C CC pull-down resistors on the CP2102 bridge. If an Android phone reports *No USB devices* with a USB-C to USB-C cable, use a USB-C OTG adapter + USB-A to USB-C cable.

---

## About MeshCore

MeshCore is a lightweight, portable C++ library that enables multi-hop packet routing for embedded projects using LoRa and other packet radios. It is designed for developers who want to create resilient, decentralized communication networks that work without the internet.

## 🔍 What is MeshCore?

MeshCore now supports a range of LoRa devices, allowing for easy flashing without the need to compile firmware manually. Users can flash a pre-built binary using tools like Adafruit ESPTool and interact with the network through a serial console.
MeshCore provides the ability to create wireless mesh networks, similar to Meshtastic and Reticulum but with a focus on lightweight multi-hop packet routing for embedded projects. Unlike Meshtastic, which is tailored for casual LoRa communication, or Reticulum, which offers advanced networking, MeshCore balances simplicity with scalability, making it ideal for custom embedded solutions, where devices (nodes) can communicate over long distances by relaying messages through intermediate nodes. This is especially useful in off-grid, emergency, or tactical situations where traditional communication infrastructure is unavailable.

## ⚡ Key Features

* Multi-Hop Packet Routing
  * Devices can forward messages across multiple nodes, extending range beyond a single radio's reach.
  * Supports up to a configurable number of hops to balance network efficiency and prevent excessive traffic.
  * Nodes use fixed roles where "Companion" nodes are not repeating messages at all to prevent adverse routing paths from being used.
* Supports LoRa Radios – Works with Heltec, RAK Wireless, and other LoRa-based hardware.
* Decentralized & Resilient – No central server or internet required; the network is self-healing.
* Low Power Consumption – Ideal for battery-powered or solar-powered devices.
* Simple to Deploy – Pre-built example applications make it easy to get started.

## 🎯 What Can You Use MeshCore For?

* Off-Grid Communication: Stay connected even in remote areas.
* Emergency Response & Disaster Recovery: Set up instant networks where infrastructure is down.
* Outdoor Activities: Hiking, camping, and adventure racing communication.
* Tactical & Security Applications: Military, law enforcement, and private security use cases.
* IoT & Sensor Networks: Collect data from remote sensors and relay it back to a central location.

## 🚀 How to Get Started

- Watch the [MeshCore QuickStart Playlist](https://www.youtube.com/watch?v=iaFltojJrAc&list=PLshzThxhw4O4WU_iZo3NmNZOv6KMrUuF9) by The Comms Channel
- Watch the [MeshCore Technical Presentation](https://www.youtube.com/watch?v=OwmkVkZQTf4) by Liam Cottle.
- Read through our [Frequently Asked Questions](./docs/faq.md) and [Documentation](https://docs.meshcore.io).
- Flash the MeshCore firmware on a supported device.
- Connect with a supported client.

For developers:

- Install [PlatformIO](https://docs.platformio.org) in [Visual Studio Code](https://code.visualstudio.com).
- Clone and open the MeshCore repository in Visual Studio Code.
- For the LilyGO T3 STM32, see the [board build and flashing guide](./variants/lilygo_t3_stm32/README.md).
- See the example applications you can modify and run:
  - [Companion Radio](./examples/companion_radio) - For use with an external chat app, over BLE, USB or Wi-Fi.
  - [KISS Modem](./examples/kiss_modem) - Serial KISS protocol bridge for host applications. ([protocol docs](./docs/kiss_modem_protocol.md))
  - [Simple Repeater](./examples/simple_repeater) - Extends network coverage by relaying messages.
  - [Simple Room Server](./examples/simple_room_server) - A simple BBS server for shared Posts.
  - [Simple Secure Chat](./examples/simple_secure_chat) - Secure terminal based text communication between devices.
  - [Simple Sensor](./examples/simple_sensor) - Remote sensor node with telemetry and alerting.

The Simple Secure Chat example can be interacted with through the Serial Monitor in Visual Studio Code, or with a Serial USB Terminal on Android.

## ⚡️ MeshCore Flasher

We have prebuilt firmware ready to flash on supported devices.

- Launch https://meshcore.io/flasher
- Select a supported device
- Flash one of the firmware types:
  - Companion, Repeater or Room Server
- Once flashing is complete, you can connect with one of the MeshCore clients below.

## 📱 MeshCore Clients

**Companion Firmware**

The companion firmware can be connected to via BLE, USB or Wi-Fi depending on the firmware type you flashed.

- Web: https://app.meshcore.nz
- Android: https://play.google.com/store/apps/details?id=com.liamcottle.meshcore.android
- iOS: https://apps.apple.com/us/app/meshcore/id6742354151?platform=iphone
- NodeJS: https://github.com/liamcottle/meshcore.js
- Python: https://github.com/fdlamotte/meshcore-cli

**Repeater and Room Server Firmware**

The repeater and room server firmware can be set up via USB in the web config tool.

- https://config.meshcore.io

They can also be managed via LoRa in the mobile app by using the Remote Management feature.

## 🛠 Hardware Compatibility

MeshCore is designed for devices listed in the [MeshCore Flasher](https://meshcore.io/flasher)

## 📜 License

MeshCore is open-source software released under the MIT License. You are free to use, modify, and distribute it for personal and commercial projects.

## Contributing

Please submit PR's using 'dev' as the base branch!
For minor changes just submit your PR and we'll try to review it, but for anything more 'impactful' please open an Issue first and start a discussion. It is better to sound out what it is you want to achieve first, and try to come to a consensus on what the best approach is, especially when it impacts the structure or architecture of this codebase.

Here are some general principles you should try to adhere to:
* Keep it simple. Please, don't think like a high-level lang programmer. Think embedded, and keep code concise, without any unnecessary layers.
* No dynamic memory allocation, except during setup/begin functions.
* Use the same brace and indenting style that's in the core source modules. (A .clang-format is probably going to be added soon, but please do NOT retroactively re-format existing code. This just creates unnecessary diffs that make finding problems harder)

Help us prioritize! Please react with thumbs-up to issues/PRs you care about most. We look at reaction counts when planning work.

### Running unit tests

To run unit tests, run the following command:

```bash
pio test --environment native --verbose
```

## Road-Map / To-Do

There are a number of fairly major features in the pipeline, with no particular time-frames attached yet. In very rough chronological order:
- [X] Companion radio: UI redesign
- [X] Repeater + Room Server: add ACL's (like Sensor Node has)
- [X] Standardise Bridge mode for repeaters
- [ ] Repeater/Bridge: Standardise the Transport Codes for zoning/filtering
- [X] Core + Repeater: enhanced zero-hop neighbour discovery
- [ ] Core: round-trip manual path support
- [ ] Companion + Apps: support for multiple sub-meshes (and 'off-grid' client repeat mode)
- [ ] Core + Apps: support for LZW message compression
- [ ] Core: dynamic CR (Coding Rate) for weak vs strong hops
- [ ] Core: new framework for hosting multiple virtual nodes on one physical device
- [ ] V2 protocol spec: discussion and consensus around V2 packet protocol, including path hashes, new encryption specs, etc

## 📞 Get Support

- Report bugs and request features on the [GitHub Issues](https://github.com/meshcore-dev/meshcore/issues) page.
- Find additional guides and components on [my site](https://buymeacoffee.com/ripplebiz).
- Join [MeshCore Discord](https://meshcore.gg) to chat with the developers and get help from the community.
