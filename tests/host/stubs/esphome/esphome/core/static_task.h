#pragma once
#include <cstdint>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
namespace esphome {
class StaticTask {
 public:
  bool create(TaskFunction_t, const char *, uint32_t, void *, UBaseType_t, bool, BaseType_t = tskNO_AFFINITY) {
    handle_ = reinterpret_cast<TaskHandle_t>(1);
    return true;
  }
  TaskHandle_t get_handle() const { return handle_; }
 private:
  TaskHandle_t handle_{nullptr};
};
}  // namespace esphome
