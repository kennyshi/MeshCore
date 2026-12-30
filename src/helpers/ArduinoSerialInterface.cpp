#include "ArduinoSerialInterface.h"

#define RECV_STATE_IDLE        0
#define RECV_STATE_HDR_FOUND   1
#define RECV_STATE_LEN1_FOUND  2
#define RECV_STATE_LEN2_FOUND  3

void ArduinoSerialInterface::updatePortState() {
  if (_portOpenFn == nullptr) return;
  bool open = _portOpenFn();
  if (_portWasOpen && !open) {
    // Host closed the USB CDC port or cable was unplugged
    _hasActivity = false;
    _state = RECV_STATE_IDLE;
  }
  _portWasOpen = open;
}

void ArduinoSerialInterface::enable() { 
  _isEnabled = true;
  _state = RECV_STATE_IDLE;
  _hasActivity = false;
  _portWasOpen = _portOpenFn != nullptr && _portOpenFn();
}
void ArduinoSerialInterface::disable() {
  _isEnabled = false;
  _hasActivity = false;
  _state = RECV_STATE_IDLE;
}

void ArduinoSerialInterface::loop() {
  if (!_isEnabled) return;
  updatePortState();
}

bool ArduinoSerialInterface::isConnected() const { 
  if (!_isEnabled) return false;
  if (_alwaysConnected) return true;
  return _hasActivity;
}

bool ArduinoSerialInterface::isWriteBusy() const {
  return false;
}

size_t ArduinoSerialInterface::writeFrame(const uint8_t src[], size_t len) {
  if (!_isEnabled || !isConnected() || _serial == nullptr || len == 0 || len > MAX_FRAME_SIZE) {
    // interface inactive or frame is invalid
    return 0;
  }

  uint8_t hdr[3];
  hdr[0] = '>';
  hdr[1] = (len & 0xFF);  // LSB
  hdr[2] = (len >> 8);    // MSB

  _serial->write(hdr, 3);
  return _serial->write(src, len);
}

size_t ArduinoSerialInterface::checkRecvFrame(uint8_t dest[]) {
  if (!_isEnabled || _serial == nullptr) return 0;
  updatePortState();

  while (_serial->available()) {
    int c = _serial->read();
    if (c < 0) break;

    switch (_state) {
      case RECV_STATE_IDLE:
        if (c == '<') {
          _state = RECV_STATE_HDR_FOUND;
        }
        break;
      case RECV_STATE_HDR_FOUND:
        _frame_len = (uint8_t)c;   // LSB
        _state = RECV_STATE_LEN1_FOUND;
        break;
      case RECV_STATE_LEN1_FOUND:
        _frame_len |= ((uint16_t)c) << 8;   // MSB
        rx_len = 0;
        _state = _frame_len > 0 ? RECV_STATE_LEN2_FOUND : RECV_STATE_IDLE;
        break;
      default:
        if (rx_len < MAX_FRAME_SIZE) {
          rx_buf[rx_len] = (uint8_t)c;   // rest of frame will be discarded if > MAX
        }
        rx_len++;
        if (rx_len >= _frame_len) {  // received a complete frame?
          if (_frame_len > MAX_FRAME_SIZE) _frame_len = MAX_FRAME_SIZE;    // truncate
          memcpy(dest, rx_buf, _frame_len);
          _state = RECV_STATE_IDLE;  // reset state, for next frame
          _hasActivity = true;
          if (_portOpenFn != nullptr) {
            _portWasOpen = _portOpenFn();
          }
          return _frame_len;
        }
    }
  }
  return 0;
}
