#pragma once
#include <array>
#include <cstddef>
#include <cstring>
#include <vector>
#include "esphome/core/helpers.h"
#if defined(USE_API_NOISE) || defined(USE_NOISE_SPARE_EPHEMERAL)
#include "esphome/components/noise/noise.h"
#endif
namespace esphome {
class StringRef {
 public:
  constexpr StringRef() = default;
  constexpr StringRef(const char *s, size_t n) : p_(s), n_(n) {}
  template <typename CharT, size_t N> constexpr static StringRef from_lit(const CharT (&s)[N]) { return StringRef(s, N - 1); }
  constexpr const char *c_str() const { return p_; }
  constexpr size_t size() const { return n_; }
 private:
  const char *p_{""};
  size_t n_{0};
};
class ProgmemStringRef {
 public:
  constexpr ProgmemStringRef() = default;
  constexpr ProgmemStringRef(const char *s, size_t n) : ref_(s, n) {}
  constexpr explicit ProgmemStringRef(const StringRef &s) : ref_(s) {}
  template <size_t N> static constexpr ProgmemStringRef from_lit(const char (&s)[N]) { return {s, N - 1}; }
  constexpr const char *progmem_ptr() const { return ref_.c_str(); }
  constexpr size_t size() const { return ref_.size(); }
  constexpr bool empty() const { return ref_.size() == 0; }
  constexpr const StringRef &ram_ref() const { return ref_; }
 private:
  StringRef ref_{};
};
}  // namespace esphome
namespace esphome::api {
struct VoiceAssistantRequest { bool start{false}; };
struct HomeassistantServiceMap { ProgmemStringRef key{}; ProgmemStringRef value{}; };
struct HomeassistantActionRequest {
  ProgmemStringRef service{};
  FixedVector<HomeassistantServiceMap> data{};
  FixedVector<HomeassistantServiceMap> data_template{};
  FixedVector<HomeassistantServiceMap> variables{};
  bool is_event{false};
};
class APIConnection {
 public:
  template <typename MsgT> bool send_message(const MsgT &) { return true; }
};
class APIServer {
 public:
  bool is_connected() const { return true; }
  bool is_connected_with_state_subscription() const { return true; }
  bool send_homeassistant_action(const HomeassistantActionRequest &) { return true; }
#ifdef USE_API_NOISE
  noise::NoiseContext &get_noise_ctx() { return noise_ctx_; }
#endif
  void on_shutdown() {}
 private:
#ifdef USE_API_NOISE
  noise::NoiseContext noise_ctx_{};
#endif
};
extern APIServer *global_api_server;
}  // namespace esphome::api
