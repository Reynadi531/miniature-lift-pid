#include "WebPanel.h"

#include <WiFi.h>

#include "Config.h"

namespace {

constexpr uint32_t kLiveMs = 100;
constexpr size_t kMaxSamples = 8;
constexpr size_t kMessageBytes = 1536;

extern const uint8_t kIndexStart[] asm("_binary_web_index_html_start");
extern const uint8_t kIndexEnd[] asm("_binary_web_index_html_end");
extern const uint8_t kStyleStart[] asm("_binary_web_style_css_start");
extern const uint8_t kStyleEnd[] asm("_binary_web_style_css_end");
extern const uint8_t kAppStart[] asm("_binary_web_app_js_start");
extern const uint8_t kAppEnd[] asm("_binary_web_app_js_end");
extern const uint8_t kFont400Start[] asm("_binary_web_barlow_400_woff2_start");
extern const uint8_t kFont400End[] asm("_binary_web_barlow_400_woff2_end");
extern const uint8_t kFont600Start[] asm("_binary_web_barlow_600_woff2_start");
extern const uint8_t kFont600End[] asm("_binary_web_barlow_600_woff2_end");

void serve(AsyncWebServer& server, const char* path, const char* type,
           const uint8_t* start, const uint8_t* end) {
  const size_t length = end - start;
  server.on(path, HTTP_GET, [=](AsyncWebServerRequest* request) {
    AsyncWebServerResponse* response =
        request->beginResponse(200, type, start, length);
    // The page changes with every firmware upload.
    response->addHeader("Cache-Control", "no-cache");
    request->send(response);
  });
}

}  // namespace

void WebPanel::begin() {
  WiFi.mode(WIFI_AP);
  WiFi.softAP(config::kWifiName, config::kWifiPassword, config::kWifiChannel);

  socket_.onEvent([this](AsyncWebSocket*, AsyncWebSocketClient* client,
                         AwsEventType type, void* arg, uint8_t* data,
                         size_t length) {
    onEvent(client, type, arg, data, length);
  });
  server_.addHandler(&socket_);
  serve(server_, "/", "text/html", kIndexStart, kIndexEnd);
  serve(server_, "/style.css", "text/css", kStyleStart, kStyleEnd);
  serve(server_, "/app.js", "text/javascript", kAppStart, kAppEnd);
  serve(server_, "/barlow-400.woff2", "font/woff2", kFont400Start, kFont400End);
  serve(server_, "/barlow-600.woff2", "font/woff2", kFont600Start, kFont600End);
  server_.onNotFound([](AsyncWebServerRequest* request) { request->send(404); });
  server_.begin();
}

// Runs in the network task, so it only queues work for the control loop.
void WebPanel::onEvent(AsyncWebSocketClient* client, AwsEventType type,
                       void* arg, uint8_t* data, size_t length) {
  if (type == WS_EVT_CONNECT) {
    // A page on a weak connection drops old graph data instead of its link.
    client->setCloseClientOnQueueFull(false);
    greet_ = true;
    return;
  }
  if (type != WS_EVT_DATA) return;
  const auto* frame = static_cast<const AwsFrameInfo*>(arg);
  const bool whole = frame->final && frame->index == 0 && frame->len == length;
  if (!whole || frame->opcode != WS_TEXT) return;

  lift::Command command;
  const char* problem = lift::parseCommand(
      reinterpret_cast<const char*>(data), length, command);
  if (!problem && !control_.send(command)) {
    problem = "The lift is busy. Try again.";
  }
  if (problem) {
    char message[160];
    const size_t n = lift::writeError(problem, message, sizeof message);
    if (n > 0) client->text(message, n);
  }
}

void WebPanel::poll(int lcdAddress) {
  const uint32_t ms = millis();
  if (ms - lastCleanup_ >= 1000) {
    lastCleanup_ = ms;
    socket_.cleanupClients();
  }
  if (ms - lastLive_ < kLiveMs) return;
  lastLive_ = ms;

  // Drained even with no page open, so a new page starts with fresh data.
  lift::Sample samples[kMaxSamples];
  const size_t count = control_.takeSamples(samples, kMaxSamples);
  if (socket_.count() == 0) return;
  // Taken after the samples, so the status always knows the move they belong to.
  const ControlLoop::Snapshot now = control_.snapshot();

  static char message[kMessageBytes];
  const bool greet = greet_.exchange(false);
  if (greet || now.status.settingsRev != sentRev_) {
    sentRev_ = now.status.settingsRev;
    const size_t n =
        lift::writeConfig(now.settings, now.status, message, sizeof message);
    if (n > 0) socket_.textAll(message, n);
  }
  if (now.status.tune.valid && (greet || now.status.tuneSeq != sentTune_)) {
    sentTune_ = now.status.tuneSeq;
    const size_t n = lift::writeTune(now.status, message, sizeof message);
    if (n > 0) socket_.textAll(message, n);
  }
  const size_t n = lift::writeLive(now.status, samples, count, lcdAddress,
                                   message, sizeof message);
  if (n > 0) socket_.textAll(message, n);
}
