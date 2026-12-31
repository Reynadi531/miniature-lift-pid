#include "ControlLoop.h"

#include <esp_task_wdt.h>

namespace {
constexpr TickType_t kPeriod = pdMS_TO_TICKS(10);
static_assert(lift::kControlDt == 0.01f, "Period and controller must agree");

constexpr UBaseType_t kPriority = 15;
constexpr BaseType_t kCore = 1;  // Wi-Fi runs on core 0
constexpr uint32_t kStackBytes = 6144;

// A hung control loop would leave the motor running. The watchdog restarts the
// chip, and the first thing setup() does is switch the motor off.
constexpr uint32_t kWatchdogSeconds = 3;

constexpr int kTicksPerSample = 2;  // 50 samples per second
constexpr UBaseType_t kSampleQueue = 100;
}  // namespace

void ControlLoop::begin(const lift::Settings& settings) {
  static lift::LiftController controller(settings);
  lift_ = &controller;
  shared_ = {controller.status(), controller.settings()};
  sensors_.begin();
  commands_ = xQueueCreate(16, sizeof(lift::Command));
  samples_ = xQueueCreate(kSampleQueue, sizeof(lift::Sample));
  configASSERT(commands_ && samples_);
  esp_task_wdt_init(kWatchdogSeconds, true);
  const BaseType_t made = xTaskCreatePinnedToCore(
      taskEntry, "lift", kStackBytes, this, kPriority, nullptr, kCore);
  configASSERT(made == pdPASS);
}

bool ControlLoop::send(const lift::Command& command) {
  return xQueueSend(commands_, &command, 0) == pdTRUE;
}

ControlLoop::Snapshot ControlLoop::snapshot() {
  portENTER_CRITICAL(&lock_);
  const Snapshot copy = shared_;
  portEXIT_CRITICAL(&lock_);
  return copy;
}

size_t ControlLoop::takeSamples(lift::Sample* out, size_t max) {
  size_t n = 0;
  while (n < max && xQueueReceive(samples_, &out[n], 0) == pdTRUE) ++n;
  return n;
}

void ControlLoop::taskEntry(void* self) {
  static_cast<ControlLoop*>(self)->run();
}

void ControlLoop::run() {
  esp_task_wdt_add(nullptr);
  TickType_t wake = xTaskGetTickCount();
  int sinceSample = 0;
  uint32_t lastRun = 0;

  for (;;) {
    vTaskDelayUntil(&wake, kPeriod);
    esp_task_wdt_reset();

    lift::Command command;
    while (xQueueReceive(commands_, &command, 0) == pdTRUE) {
      lift::apply(command, *lift_);
    }
    motor_.apply(lift_->tick(sensors_.read()));

    const Snapshot now{lift_->status(), lift_->settings()};
    portENTER_CRITICAL(&lock_);
    shared_ = now;
    portEXIT_CRITICAL(&lock_);

    // The first sample of a run falls on its first tick, so the page can take it
    // as time zero. Time constants are only a few samples long.
    if (now.status.moveId != lastRun) {
      lastRun = now.status.moveId;
      sinceSample = kTicksPerSample;
    }
    if (++sinceSample >= kTicksPerSample) {
      sinceSample = 0;
      const lift::Sample sample = lift_->sample(millis());
      if (xQueueSend(samples_, &sample, 0) != pdTRUE) {
        lift::Sample oldest;
        xQueueReceive(samples_, &oldest, 0);
        xQueueSend(samples_, &sample, 0);
      }
    }
  }
}
