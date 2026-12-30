#pragma once

#include "BaseSerialInterface.h"

#ifndef MAX_INTERFACES
  // ble, usb, wifi, websocket, ethernet
  #define MAX_INTERFACES 5
#endif

enum class InterfaceType : uint8_t {
  NONE,
  Bluetooth,
  USB,
  WiFi,
  WebSocket,
  Ethernet,
  HardwareSerial
};

class MultiSerialInterface : public BaseSerialInterface {
private:

  struct RegisteredInterface {
    InterfaceType type = InterfaceType::NONE;
    BaseSerialInterface* instance = nullptr;
  };

  bool _enabled = false;
  RegisteredInterface _interfaces[MAX_INTERFACES] = {};
  BaseSerialInterface* _last_rx_iface = nullptr;
  BaseSerialInterface* _contacts_iface = nullptr;
  int _poll_idx = 0;

  static constexpr uint8_t FRAME_CODE_CONTACTS_START  = 2;
  static constexpr uint8_t FRAME_CODE_CONTACT         = 3;
  static constexpr uint8_t FRAME_CODE_END_OF_CONTACTS = 4;
  static constexpr uint8_t FRAME_CODE_SELF_INFO       = 5;
  static constexpr uint8_t FRAME_CODE_PUSH_MIN        = 0x80;

public:
  bool addInterface(InterfaceType type, BaseSerialInterface* iface) {
    // make sure an interface was provided
    if(iface == nullptr){
      return false;
    }

    // put it in the first free slot
    for(int i = 0; i < MAX_INTERFACES; i++){
      if(_interfaces[i].instance == nullptr){
        _interfaces[i].instance = iface;
        _interfaces[i].type = type;
        return true;
      }
    }

    // no free slots available
    return false;
  }

  bool removeInterface(BaseSerialInterface* iface) {
    // make sure an interface was provided
    if(iface == nullptr){
      return false;
    }

    // find and remove interface
    for(int i = 0; i < MAX_INTERFACES; i++){
      if(_interfaces[i].instance == iface){
        if(_last_rx_iface == iface) _last_rx_iface = nullptr;
        if(_contacts_iface == iface) _contacts_iface = nullptr;
        _interfaces[i] = {};
        return true;
      }
    }

    // interface not found
    return false;
  }

  void enableBluetooth() {
    for(auto& iface : _interfaces){
      if(iface.instance && iface.type == InterfaceType::Bluetooth){
        iface.instance->enable();
      }
    }
  }

  void disableBluetooth() {
    for(auto& iface : _interfaces){
      if(iface.instance && iface.type == InterfaceType::Bluetooth){
        iface.instance->disable();
        if(_last_rx_iface == iface.instance) _last_rx_iface = nullptr;
        if(_contacts_iface == iface.instance) _contacts_iface = nullptr;
      }
    }
  }

  bool isBluetoothEnabled() {
    for(auto& iface : _interfaces){
      if(iface.instance && iface.type == InterfaceType::Bluetooth){
        return iface.instance->isEnabled();
      }
    }
    return false; 
  }

  // enable all interfaces
  void enable() override {
    _enabled = true;
    for(auto& iface : _interfaces){
      if(iface.instance){
        iface.instance->enable();
      }
    }
  }

  // disable all interfaces
  void disable() override {
    _enabled = false;
    _last_rx_iface = nullptr;
    _contacts_iface = nullptr;
    for(auto& iface : _interfaces){
      if(iface.instance){
        iface.instance->disable();
      }
    }
  }

  bool isEnabled() const override { 
    return _enabled; 
  }

  bool isConnected() const override {
    // not connected when disabled
    if(!_enabled){
      return false;
    }
    
    // check if any interface is connected
    for(const auto& iface : _interfaces){
      if(iface.instance && iface.instance->isEnabled() && iface.instance->isConnected()) {
        return true;
      }
    }

    // nothing connected
    return false;
  }

  // loop all interfaces
  void loop() override {
    for(auto& iface : _interfaces){
      if(iface.instance){
        iface.instance->loop();
      }
    }
  }

  bool isWriteBusy() const override {
    // not busy when disabled
    if(!_enabled){
      return false;
    }

    // when streaming a contact list, pace according to the requesting interface only
    if(_contacts_iface != nullptr){
      return _contacts_iface->isEnabled() && _contacts_iface->isConnected() && _contacts_iface->isWriteBusy();
    }

    // check if any connected interface is busy
    for(const auto& iface : _interfaces){
      if(iface.instance && iface.instance->isEnabled() && iface.instance->isConnected() && iface.instance->isWriteBusy()){
        return true;
      }
    }

    // nothing busy
    return false;
  }

  size_t writeFrame(const uint8_t src[], size_t len) override {
    // don't write when disabled or nothing provided
    if(!_enabled || len == 0){
      return 0;
    }

    uint8_t code = src[0];
    if(code < FRAME_CODE_PUSH_MIN){
      BaseSerialInterface* target = nullptr;
      if(code == FRAME_CODE_CONTACTS_START){
        _contacts_iface = _last_rx_iface;
        target = _last_rx_iface;
      } else if(code == FRAME_CODE_CONTACT && _contacts_iface != nullptr){
        target = _contacts_iface;
      } else if(code == FRAME_CODE_END_OF_CONTACTS && _contacts_iface != nullptr){
        target = _contacts_iface;
        _contacts_iface = nullptr;
      } else {
        if(code == FRAME_CODE_SELF_INFO){
          _contacts_iface = nullptr;
        }
        target = _last_rx_iface;
      }

      if(target != nullptr){
        if(target->isEnabled() && target->isConnected()){
          return target->writeFrame(src, len);
        }
        return 0;
      }
    }

    // broadcast push frames (>= 0x80) and fallback writes to all enabled & connected interfaces
    size_t written = 0;
    for(auto& iface : _interfaces){
      if(iface.instance && iface.instance->isEnabled() && iface.instance->isConnected()){
        if(iface.instance->writeFrame(src, len) == len){
          written = len;
        }
      }
    }

    return written;
  }

  size_t checkRecvFrame(uint8_t dest[]) override {
    // don't read when disabled
    if(!_enabled){
      return 0;
    }

    // round-robin poll across all enabled interfaces to avoid starving later slots
    for(int n = 0; n < MAX_INTERFACES; n++){
      int idx = (_poll_idx + n) % MAX_INTERFACES;
      auto& iface = _interfaces[idx];
      if(iface.instance && iface.instance->isEnabled()){
        size_t frameSize = iface.instance->checkRecvFrame(dest);
        if(frameSize > 0){
          _last_rx_iface = iface.instance;
          _poll_idx = (idx + 1) % MAX_INTERFACES;
          return frameSize; 
        }
      }
    }

    // no frame received
    return 0;
  }

};
