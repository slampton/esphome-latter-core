#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>
namespace esphome {
template <typename T> class FixedVector {
 public:
  void init(size_t n) { data_.reserve(n); }
  void push_back(const T &v) { data_.push_back(v); }
  T &emplace_back() { return data_.emplace_back(); }
  operator std::vector<T>() const { return data_; }
 private:
  std::vector<T> data_{};
};
template <typename T> class RAMAllocator {
 public:
  enum Flags : uint8_t { NONE = 0, ALLOW_FAILURE = 1, ALLOC_EXTERNAL = 2, ALLOC_INTERNAL = 4 };
  explicit RAMAllocator(uint8_t = NONE) {}
  T *allocate(size_t n) { return new T[n]; }
  void deallocate(T *p, size_t) { delete[] p; }
};
class HighFrequencyLoopRequester {
 public:
  void start() {}
  void stop() {}
  static bool is_high_frequency() { return false; }
};
}  // namespace esphome
