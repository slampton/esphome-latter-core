#pragma once
#include <string>
#include "esphome/components/display/display.h"
#include "esphome/core/component.h"
namespace esphome::online_image {
class OnlineImage : public PollingComponent, public display::BaseImage {
 public:
  void set_url(const std::string &) {}
  void release() {}
  const uint8_t *get_data_start() const { return nullptr; }
};
}  // namespace esphome::online_image
