#pragma once

#include "BaseSerialInterface.h"
#include <Arduino.h>

class ArduinoSerialInterface : public BaseSerialInterface {
public:
  typedef bool (*PortOpenFn)();

private:
  bool _isEnabled;
  bool _alwaysConnected;
  bool _hasActivity;
  bool _portWasOpen;
  PortOpenFn _portOpenFn;
  uint8_t _state;
  uint16_t _frame_len;
  uint16_t rx_len;
  Stream* _serial;
  uint8_t rx_buf[MAX_FRAME_SIZE];

  void updatePortState();

public:
  ArduinoSerialInterface()
    : _isEnabled(false),
      _alwaysConnected(true),
      _hasActivity(false),
      _portWasOpen(false),
      _portOpenFn(nullptr),
      _state(0),
      _frame_len(0),
      rx_len(0),
      _serial(nullptr) {}

  void begin(Stream& serial, bool always_connected = true, PortOpenFn port_open_fn = nullptr) {
    _serial = &serial;
    _alwaysConnected = always_connected;
    _portOpenFn = port_open_fn;
    _hasActivity = false;
    _portWasOpen = port_open_fn != nullptr && port_open_fn();
  #ifdef RAK_4631
    pinMode(WB_IO2, OUTPUT);
  #endif  
  }

  // BaseSerialInterface methods
  void enable() override;
  void disable() override;
  bool isEnabled() const override { return _isEnabled; }

  bool isConnected() const override;
  void loop() override;

  bool isWriteBusy() const override;
  size_t writeFrame(const uint8_t src[], size_t len) override;
  size_t checkRecvFrame(uint8_t dest[]) override;
};