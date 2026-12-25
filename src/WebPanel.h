#pragma once

#include <ESPAsyncWebServer.h>

#include <atomic>

#include "ControlLoop.h"

// Serves the page in web/ and streams live data to it over a WebSocket.
class WebPanel {
 public:
  explicit WebPanel(ControlLoop& control)
      : control_(control), server_(80), socket_("/ws") {}

  void begin();
  void poll(const ControlLoop::Snapshot& now, int lcdAddress);

 private:
  void onEvent(AsyncWebSocketClient* client, AwsEventType type, void* arg,
               uint8_t* data, size_t length);

  ControlLoop& control_;
  AsyncWebServer server_;
  AsyncWebSocket socket_;

  // Set from the network task when a page connects.
  std::atomic<bool> greet_{false};
  uint32_t lastLive_ = 0;
  uint32_t lastCleanup_ = 0;
  uint32_t sentRev_ = 0;
  uint32_t sentTune_ = 0;
};
