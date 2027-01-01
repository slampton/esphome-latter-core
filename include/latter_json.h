#pragma once

// ==============================================================================
// Latter Core: Zero-Allocation Streaming RFC 8259 JSON Cursor & Writer
// (include/latter_json.h)
// Pure C++20 stdlib leaf — zero external deps, zero recursion, zero DOM heap
// allocation, O(1) stack (< 512 B) for ESP32-S3/P4 loopTask & ASan/UBSan host.
// ==============================================================================

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <type_traits>

namespace latter_core {

enum class JsonType : uint8_t {
  Invalid = 0,
  Null    = 1,
  Bool    = 2,
  Number  = 3,
  String  = 4,
  Array   = 5,
  Object  = 6,
};

struct JsonObjectIter {
  bool first = true;
};

struct JsonArrayIter {
  bool first = true;
};

// Pure RFC 8259 UTF-8 JSON string escaper (appends escaped inner content without outer quotes).
void append_json_escaped(std::string &out, std::string_view sv);

// Iterative, zero-heap, zero-recursion RFC 8259 pull parser over std::string_view.
class JsonCursor {
 public:
  static constexpr size_t kMaxNestingDepth = 16U;

  explicit constexpr JsonCursor(std::string_view src) noexcept : src_(src) {}

  constexpr bool ok() const noexcept { return !error_; }
  constexpr size_t pos() const noexcept { return pos_; }
  constexpr size_t size() const noexcept { return src_.size(); }
  constexpr std::string_view source() const noexcept { return src_; }

  void skip_ws() noexcept;
  bool at_end() noexcept;
  JsonType peek_type() noexcept;

  // Object pull iteration:
  //   JsonObjectIter it{};
  //   if (!cur.enter_object(it)) return false;
  //   while (cur.next_key(it, key, scratch)) { ... }
  //   if (!cur.ok()) return false;
  bool enter_object(JsonObjectIter &it) noexcept;
  bool next_key(JsonObjectIter &it, std::string_view &out_key, std::string &scratch);

  // Array pull iteration:
  //   JsonArrayIter it{};
  //   if (!cur.enter_array(it)) return false;
  //   while (cur.next_elem(it)) { ... }
  //   if (!cur.ok()) return false;
  bool enter_array(JsonArrayIter &it) noexcept;
  bool next_elem(JsonArrayIter &it) noexcept;

  // Strict scalar readers.
  bool read_null() noexcept;
  bool read_bool(bool &out) noexcept;
  bool read_int(int &out) noexcept;
  bool read_u32(uint32_t &out) noexcept;
  bool read_float(float &out) noexcept;
  bool read_string(std::string &out);
  template <typename StrT>
    requires(!std::is_same_v<std::remove_cvref_t<StrT>, std::string> &&
             requires(StrT &s, const char *p, size_t n) {
               s.clear();
               s.reserve(n);
               s.assign(p, n);
               s.append(p, n);
             })
  bool read_string(StrT &out) {
    return read_string_sink_(
        &out,
        +[](void *ctx, const char *p, size_t n) { static_cast<StrT *>(ctx)->assign(p, n); },
        +[](void *ctx, size_t cap) {
          auto *s = static_cast<StrT *>(ctx);
          s->clear();
          s->reserve(cap);
        },
        +[](void *ctx, const char *p, size_t n) { static_cast<StrT *>(ctx)->append(p, n); });
  }
  // Zero-copy fast path when string contains no backslash escapes; otherwise decodes into scratch.
  bool read_string_view(std::string_view &out, std::string &scratch);
  // Zero-allocation bounded UTF-8 safe decode directly into char[cap] (always NUL-terminated).
  bool read_bounded_cstr(char *dst, size_t cap) noexcept;
  template <size_t N>
  bool read_bounded_cstr(char (&dst)[N]) noexcept {
    static_assert(N > 0U, "Destination buffer must be non-empty");
    return read_bounded_cstr(dst, N);
  }

  // Tolerant domain-parser helpers: accept null (returning fallback), string-encoded scalars,
  // or native JSON numbers/booleans, while rejecting malformed JSON or non-scalar containers.
  bool read_string_or_null(std::string &out);
  template <typename StrT>
    requires(!std::is_same_v<std::remove_cvref_t<StrT>, std::string> &&
             requires(StrT &s, const char *p, size_t n) {
               s.clear();
               s.reserve(n);
               s.assign(p, n);
               s.append(p, n);
             })
  bool read_string_or_null(StrT &out) {
    const JsonType t = peek_type();
    if (t == JsonType::Null) {
      out.clear();
      return read_null();
    }
    if (t == JsonType::String) {
      return read_string(out);
    }
    return fail();
  }
  bool read_string_view_or_null(std::string_view &out, std::string &scratch);
  bool read_bounded_cstr_or_null(char *dst, size_t cap) noexcept;
  template <size_t N>
  bool read_bounded_cstr_or_null(char (&dst)[N]) noexcept {
    static_assert(N > 0U, "Destination buffer must be non-empty");
    return read_bounded_cstr_or_null(dst, N);
  }
  bool read_int_or(int &out, int fallback = 0) noexcept;
  bool read_u32_or(uint32_t &out, uint32_t fallback = 0U) noexcept;
  bool read_float_or(float &out, float fallback = NAN) noexcept;
  bool read_bool_or(bool &out, bool fallback = false) noexcept;
  // Reads any JSON scalar (string, bool -> "1"/"0", number -> raw token, null -> "") into out_sv.
  bool read_scalar_as_sv(std::string_view &out, std::string &scratch);
  bool read_scalar_as_string(std::string &out);
  template <typename StrT>
    requires(!std::is_same_v<std::remove_cvref_t<StrT>, std::string> &&
             requires(StrT &s, const char *p, size_t n) {
               s.clear();
               s.reserve(n);
               s.assign(p, n);
               s.append(p, n);
             })
  bool read_scalar_as_string(StrT &out) {
    const JsonType t = peek_type();
    if (t == JsonType::String) return read_string(out);
    if (t == JsonType::Null) {
      out.clear();
      return read_null();
    }
    if (t == JsonType::Bool) {
      bool b = false;
      if (!read_bool(b)) return false;
      out.assign(b ? "1" : "0", 1U);
      return true;
    }
    if (t == JsonType::Number) {
      std::string_view raw;
      if (!scan_number_raw(raw)) return false;
      out.assign(raw.data(), raw.size());
      return true;
    }
    return fail();
  }

  // Iterative (non-recursive) RFC 8259 value skipper (up to kMaxNestingDepth).
  bool skip_value() noexcept;
  // Captures the exact validated raw JSON slice of the next value (object/array/scalar).
  bool read_raw_value(std::string_view &out) noexcept;

 private:
  bool fail() noexcept {
    error_ = true;
    return false;
  }
  bool scan_string_raw(size_t &content_start, size_t &content_end, bool &has_escape) noexcept;
  bool scan_number_raw(std::string_view &raw) noexcept;
  bool read_string_sink_(void *ctx,
                         void (*assign_fn)(void *, const char *, size_t),
                         void (*prepare_fn)(void *, size_t),
                         void (*append_fn)(void *, const char *, size_t));
  bool decode_escaped_string_to(size_t content_start, size_t content_end, std::string &out) noexcept;
  bool decode_escaped_string_bounded(size_t content_start, size_t content_end, char *dst, size_t cap) noexcept;
  static bool parse_hex4(std::string_view src, size_t at, uint32_t &out) noexcept;
  static void append_utf8_cp(uint32_t cp, std::string &out);
  static size_t encode_utf8_cp(uint32_t cp, char out[4]) noexcept;

  std::string_view src_{};
  size_t pos_ = 0U;
  bool error_ = false;
};

// Lightweight compact JSON builder appending directly into caller's std::string.
class JsonWriter {
 public:
  explicit JsonWriter(std::string &out) noexcept : out_(out) {}

  void begin_object();
  void end_object();
  void begin_array();
  void end_array();

  void key(std::string_view k);
  void val_str(std::string_view s);
  void val_int(int64_t v);
  void val_u32(uint32_t v);
  void val_bool(bool b);
  void val_null();
  void val_raw(std::string_view raw_json);

  void kv_str(std::string_view k, std::string_view v) {
    key(k);
    val_str(v);
  }
  void kv_int(std::string_view k, int64_t v) {
    key(k);
    val_int(v);
  }
  void kv_u32(std::string_view k, uint32_t v) {
    key(k);
    val_u32(v);
  }
  void kv_bool(std::string_view k, bool b) {
    key(k);
    val_bool(b);
  }
  void kv_raw(std::string_view k, std::string_view raw_json) {
    key(k);
    val_raw(raw_json);
  }

 private:
  void before_value();

  std::string &out_;
  uint32_t depth_ = 0U;
  uint32_t need_comma_mask_ = 0U;
  bool after_key_ = false;
};

// Parse canonical Protocol v1 JSON envelope: {"v":1,"e":<epoch>,"r":<rev>,"d":{...}}
// Keys may appear in any order; unknown top-level keys are validated and skipped.
// Returns true iff JSON is valid, v == expected_version, e > 0, r > 0, and "d" is a JSON object.
bool parse_proto_json_envelope(std::string_view payload,
                               int expected_version,
                               uint32_t &out_epoch,
                               uint32_t &out_rev,
                               std::string_view &out_data_obj) noexcept;

}  // namespace latter_core
