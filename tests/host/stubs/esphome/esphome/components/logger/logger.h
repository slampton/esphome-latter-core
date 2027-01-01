#pragma once
namespace esphome::logger {
class Logger {
 public:
  void replay_boot_logs() {}
};
extern Logger *global_logger;
}  // namespace esphome::logger
