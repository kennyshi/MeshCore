#include "SerialWebSocketInterface.h"

#if defined(ENABLE_WEB_INTERFACE) && defined(ESP32)

#include "web/WebClientHtml.h"
#include <string.h>

SerialWebSocketInterface::SerialWebSocketInterface()
  : _server(nullptr),
    _ws("/ws"),
    _isEnabled(false),
    _started(false),
    _activeClientId(0),
    _clearTxPending(false),
    _lastCleanup(0),
    _txQueueLen(0) {
  _rxQueue = xQueueCreateStatic(
    WS_RX_QUEUE_SIZE, sizeof(Frame), _rxQueueStorage, &_rxQueueState
  );
}

SerialWebSocketInterface::~SerialWebSocketInterface() {
  if (_server) {
    _server->end();
    delete _server;
    _server = nullptr;
  }
}

void SerialWebSocketInterface::begin(uint16_t port) {
  if (_started) return;

  _server = new AsyncWebServer(port);
  _ws.onEvent([this](AsyncWebSocket* server, AsyncWebSocketClient* client,
                     AwsEventType type, void* arg, uint8_t* data, size_t len) {
    handleWsEvent(server, client, type, arg, data, len);
  });
  _server->addHandler(&_ws);

  _server->on("/", HTTP_GET, [](AsyncWebServerRequest* request) {
    AsyncWebServerResponse* response = request->beginResponse(
      200, "text/html; charset=utf-8", WEB_CLIENT_HTML_GZ, WEB_CLIENT_HTML_GZ_LEN
    );
    response->addHeader("Content-Encoding", "gzip");
    response->addHeader("Cache-Control", "no-cache");
    request->send(response);
  });

  _server->onNotFound([](AsyncWebServerRequest* request) {
    request->redirect("/");
  });

  _server->begin();
  _started = true;
}

void SerialWebSocketInterface::handleWsEvent(AsyncWebSocket* server, AsyncWebSocketClient* client,
                                             AwsEventType type, void* arg, uint8_t* data, size_t len) {
  (void)server;
  switch (type) {
    case WS_EVT_CONNECT: {
      uint32_t prev = _activeClientId;
      _activeClientId = client->id();
      _clearTxPending = true;
      xQueueReset(_rxQueue);
      if (prev != 0 && prev != client->id()) {
        _ws.close(prev);
      }
      break;
    }
    case WS_EVT_DISCONNECT:
    case WS_EVT_ERROR: {
      if (_activeClientId == client->id()) {
        _activeClientId = 0;
        _clearTxPending = true;
        xQueueReset(_rxQueue);
      }
      break;
    }
    case WS_EVT_DATA: {
      if (!_isEnabled || _activeClientId != client->id()) return;
      AwsFrameInfo* info = (AwsFrameInfo*)arg;
      if (info && info->final && info->index == 0 && info->len == len &&
          info->opcode == WS_BINARY && len > 0 && len <= MAX_FRAME_SIZE) {
        Frame f;
        f.len = (uint8_t)len;
        memcpy(f.buf, data, len);
        xQueueSend(_rxQueue, &f, 0);
      }
      break;
    }
    default:
      break;
  }
}

void SerialWebSocketInterface::disconnectClient() {
  uint32_t id = _activeClientId;
  _activeClientId = 0;
  _clearTxPending = false;
  _txQueueLen = 0;
  xQueueReset(_rxQueue);
  if (id != 0) {
    _ws.close(id);
  }
}

void SerialWebSocketInterface::enable() {
  if (_isEnabled) return;
  _isEnabled = true;
  _txQueueLen = 0;
  _clearTxPending = false;
  xQueueReset(_rxQueue);
}

void SerialWebSocketInterface::disable() {
  _isEnabled = false;
  disconnectClient();
}

bool SerialWebSocketInterface::isConnected() const {
  return _isEnabled && _activeClientId != 0;
}

bool SerialWebSocketInterface::isWriteBusy() const {
  if (!isConnected()) return false;
  if (_txQueueLen >= (WS_TX_QUEUE_SIZE * 2 / 3)) return true;
  uint32_t id = _activeClientId;
  return id != 0 && !_ws.availableForWrite(id);
}

size_t SerialWebSocketInterface::writeFrame(const uint8_t src[], size_t len) {
  if (!isConnected() || len == 0 || len > MAX_FRAME_SIZE) {
    return 0;
  }
  if (_clearTxPending) {
    _txQueueLen = 0;
    _clearTxPending = false;
  }
  if (_txQueueLen >= WS_TX_QUEUE_SIZE) {
    return 0;
  }
  _txQueue[_txQueueLen].len = (uint8_t)len;
  memcpy(_txQueue[_txQueueLen].buf, src, len);
  _txQueueLen++;
  return len;
}

void SerialWebSocketInterface::drainTx() {
  if (!_isEnabled) return;

  if (_clearTxPending) {
    _txQueueLen = 0;
    _clearTxPending = false;
  }

  unsigned long now = millis();
  if (now - _lastCleanup >= 1000) {
    _lastCleanup = now;
    _ws.cleanupClients(1);
  }

  uint32_t id = _activeClientId;
  if (id == 0) {
    _txQueueLen = 0;
    return;
  }

  // Send at most a few queued frames per loop tick while socket queue has room
  int sent = 0;
  while (_txQueueLen > 0 && sent < 4 && _ws.availableForWrite(id)) {
    if (!_ws.binary(id, _txQueue[0].buf, _txQueue[0].len)) {
      break;
    }
    _txQueueLen--;
    for (int i = 0; i < _txQueueLen; i++) {
      _txQueue[i] = _txQueue[i + 1];
    }
    sent++;
  }
}

void SerialWebSocketInterface::loop() {
  drainTx();
}

size_t SerialWebSocketInterface::checkRecvFrame(uint8_t dest[]) {
  if (!_isEnabled) return 0;
  drainTx();

  Frame f;
  if (xQueueReceive(_rxQueue, &f, 0) == pdTRUE) {
    memcpy(dest, f.buf, f.len);
    return f.len;
  }
  return 0;
}

#endif
