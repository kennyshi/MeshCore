#pragma once

#if defined(ENABLE_WEB_INTERFACE) && defined(ESP32)

#include "../BaseSerialInterface.h"
#include <ESPAsyncWebServer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#ifndef WEB_SERVER_PORT
  #define WEB_SERVER_PORT 80
#endif

#ifndef WS_RX_QUEUE_SIZE
  #define WS_RX_QUEUE_SIZE 8
#endif

#ifndef WS_TX_QUEUE_SIZE
  #define WS_TX_QUEUE_SIZE 16
#endif

class SerialWebSocketInterface : public BaseSerialInterface {
  struct Frame {
    uint8_t len;
    uint8_t buf[MAX_FRAME_SIZE];
  };

  AsyncWebServer* _server;
  mutable AsyncWebSocket _ws;
  bool _isEnabled;
  bool _started;
  volatile uint32_t _activeClientId;
  volatile bool _clearTxPending;
  unsigned long _lastCleanup;

  StaticQueue_t _rxQueueState;
  uint8_t _rxQueueStorage[WS_RX_QUEUE_SIZE * sizeof(Frame)];
  QueueHandle_t _rxQueue;

  int _txQueueLen;
  Frame _txQueue[WS_TX_QUEUE_SIZE];

  void handleWsEvent(AsyncWebSocket* server, AsyncWebSocketClient* client,
                     AwsEventType type, void* arg, uint8_t* data, size_t len);
  void drainTx();

public:
  SerialWebSocketInterface();
  ~SerialWebSocketInterface();

  void begin(uint16_t port = WEB_SERVER_PORT);
  void disconnectClient();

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

#endif
