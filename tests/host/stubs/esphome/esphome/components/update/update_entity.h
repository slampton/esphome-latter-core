#pragma once
#include <string>
namespace esphome::update {
struct UpdateInfo {
  std::string latest_version{};
  std::string summary{};
};
class UpdateEntity {
 public:
  virtual ~UpdateEntity() = default;
  UpdateInfo update_info{};
  virtual void check() {}
  virtual void perform(bool) {}
  void perform() { this->perform(false); }
};
}  // namespace esphome::update
