#if __has_include("latter_json.h")
#include "latter_json.h"
#else
#include "../../include/latter_json.h"
#endif

#include <charconv>
#include <climits>
#include <cstdio>
#include <cstring>
#include <limits>
#include <system_error>

namespace latter_core {

void append_json_escaped(std::string &out, std::string_view sv) {
  for (unsigned char c : sv) {
    switch (c) {
      case '"':  out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\b': out += "\\b";  break;
      case '\f': out += "\\f";  break;
      case '\n': out += "\\n";  break;
      case '\r': out += "\\r";  break;
      case '\t': out += "\\t";  break;
      default:
        if (c < 0x20U) {
          char esc[7];
          std::snprintf(esc, sizeof(esc), "\\u%04x", static_cast<unsigned>(c));
          out += esc;
        } else {
          out.push_back(static_cast<char>(c));
        }
        break;
    }
  }
}

namespace {

inline bool is_json_ws(char c) noexcept {
  return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

inline int json_hex_nibble(char c) noexcept {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
  if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
  return -1;
}

inline bool parse_ascii_int(std::string_view sv, int &out) noexcept {
  if (sv.empty()) return false;
  int v = 0;
  const auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), v, 10);
  if (ec == std::errc{} && ptr == sv.data() + sv.size()) {
    out = v;
    return true;
  }
  // Fallback for integral or decimal floats in JSON (e.g. 72.0 or 1e2).
  // Use double because INT_MIN/INT_MAX are exact in IEEE-754 float64 (float32 rounds INT_MAX up to 2^31).
  double dv = 0.0;
  const auto [fptr, fec] = std::from_chars(sv.data(), sv.data() + sv.size(), dv);
  if (fec != std::errc{} || fptr != sv.data() + sv.size() || !std::isfinite(dv)) {
    return false;
  }
  if (dv < static_cast<double>(INT_MIN) || dv > static_cast<double>(INT_MAX)) {
    return false;
  }
  out = static_cast<int>(dv);
  return true;
}

inline bool parse_ascii_u32(std::string_view sv, uint32_t &out) noexcept {
  if (sv.empty() || sv.front() == '-') return false;
  uint32_t v = 0U;
  const auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), v, 10);
  if (ec != std::errc{} || ptr != sv.data() + sv.size()) return false;
  out = v;
  return true;
}

inline bool parse_ascii_float(std::string_view sv, float &out) noexcept {
  if (sv.empty()) return false;
  float fv = 0.0f;
  const auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), fv);
  if (ec != std::errc{} || ptr != sv.data() + sv.size() || !std::isfinite(fv)) {
    return false;
  }
  out = fv;
  return true;
}

inline size_t utf8_safe_len(std::string_view sv, size_t max_bytes) noexcept {
  if (sv.size() <= max_bytes) return sv.size();
  if (max_bytes == 0U) return 0U;
  size_t end = max_bytes;
  while (end > 0U && (static_cast<unsigned char>(sv[end]) & 0xC0U) == 0x80U) {
    --end;
  }
  if (end > 0U) {
    size_t lead = end - 1U;
    while (lead > 0U && (static_cast<unsigned char>(sv[lead]) & 0xC0U) == 0x80U) {
      --lead;
    }
    const unsigned char lb = static_cast<unsigned char>(sv[lead]);
    size_t seq_len = 1U;
    if ((lb & 0x80U) == 0x00U) seq_len = 1U;
    else if ((lb & 0xE0U) == 0xC0U) seq_len = 2U;
    else if ((lb & 0xF0U) == 0xE0U) seq_len = 3U;
    else if ((lb & 0xF8U) == 0xF0U) seq_len = 4U;
    else return lead;
    if (lead + seq_len > end) {
      end = lead;
    }
  }
  return end;
}

}  // namespace

void JsonCursor::skip_ws() noexcept {
  while (pos_ < src_.size() && is_json_ws(src_[pos_])) {
    ++pos_;
  }
}

bool JsonCursor::at_end() noexcept {
  skip_ws();
  return pos_ >= src_.size();
}

JsonType JsonCursor::peek_type() noexcept {
  if (error_) return JsonType::Invalid;
  skip_ws();
  if (pos_ >= src_.size()) return JsonType::Invalid;
  const char c = src_[pos_];
  if (c == '{') return JsonType::Object;
  if (c == '[') return JsonType::Array;
  if (c == '"') return JsonType::String;
  if (c == 't' || c == 'f') return JsonType::Bool;
  if (c == 'n') return JsonType::Null;
  if (c == '-' || (c >= '0' && c <= '9')) return JsonType::Number;
  return JsonType::Invalid;
}

bool JsonCursor::parse_hex4(std::string_view src, size_t at, uint32_t &out) noexcept {
  if (at + 4U > src.size()) return false;
  uint32_t acc = 0U;
  for (size_t i = 0U; i < 4U; ++i) {
    const int nib = json_hex_nibble(src[at + i]);
    if (nib < 0) return false;
    acc = (acc << 4U) | static_cast<uint32_t>(nib);
  }
  out = acc;
  return true;
}

size_t JsonCursor::encode_utf8_cp(uint32_t cp, char out[4]) noexcept {
  if (cp <= 0x7FU) {
    out[0] = static_cast<char>(cp);
    return 1U;
  }
  if (cp <= 0x7FFU) {
    out[0] = static_cast<char>(0xC0U | (cp >> 6U));
    out[1] = static_cast<char>(0x80U | (cp & 0x3FU));
    return 2U;
  }
  if (cp <= 0xFFFFU) {
    out[0] = static_cast<char>(0xE0U | (cp >> 12U));
    out[1] = static_cast<char>(0x80U | ((cp >> 6U) & 0x3FU));
    out[2] = static_cast<char>(0x80U | (cp & 0x3FU));
    return 3U;
  }
  if (cp <= 0x10FFFFU) {
    out[0] = static_cast<char>(0xF0U | (cp >> 18U));
    out[1] = static_cast<char>(0x80U | ((cp >> 12U) & 0x3FU));
    out[2] = static_cast<char>(0x80U | ((cp >> 6U) & 0x3FU));
    out[3] = static_cast<char>(0x80U | (cp & 0x3FU));
    return 4U;
  }
  return 0U;
}

void JsonCursor::append_utf8_cp(uint32_t cp, std::string &out) {
  char buf[4];
  const size_t n = encode_utf8_cp(cp, buf);
  if (n > 0U) out.append(buf, n);
}

bool JsonCursor::scan_string_raw(size_t &content_start, size_t &content_end, bool &has_escape) noexcept {
  if (error_) return false;
  skip_ws();
  if (pos_ >= src_.size() || src_[pos_] != '"') return fail();
  ++pos_;
  content_start = pos_;
  has_escape = false;
  while (pos_ < src_.size()) {
    const unsigned char uc = static_cast<unsigned char>(src_[pos_]);
    if (uc == '"') {
      content_end = pos_;
      ++pos_;
      return true;
    }
    if (uc < 0x20U) {
      return fail();  // RFC 8259 forbids unescaped control characters in strings
    }
    if (uc == '\\') {
      has_escape = true;
      ++pos_;
      if (pos_ >= src_.size()) return fail();
      const char esc = src_[pos_++];
      switch (esc) {
        case '"':
        case '\\':
        case '/':
        case 'b':
        case 'f':
        case 'n':
        case 'r':
        case 't':
          break;
        case 'u': {
          uint32_t u1 = 0U;
          if (!parse_hex4(src_, pos_, u1)) return fail();
          pos_ += 4U;
          if (u1 >= 0xDC00U && u1 <= 0xDFFFU) {
            return fail();  // Lone low surrogate
          }
          if (u1 >= 0xD800U && u1 <= 0xDBFFU) {
            if (pos_ + 6U > src_.size() || src_[pos_] != '\\' || src_[pos_ + 1U] != 'u') {
              return fail();  // Missing low surrogate pair
            }
            uint32_t u2 = 0U;
            if (!parse_hex4(src_, pos_ + 2U, u2) || u2 < 0xDC00U || u2 > 0xDFFFU) {
              return fail();  // Invalid low surrogate
            }
            pos_ += 6U;
          }
          break;
        }
        default:
          return fail();
      }
      continue;
    }
    ++pos_;
  }
  return fail();  // Unterminated string
}

bool JsonCursor::decode_escaped_string_to(size_t content_start, size_t content_end, std::string &out) noexcept {
  out.clear();
  out.reserve(content_end - content_start);
  size_t i = content_start;
  while (i < content_end) {
    const char c = src_[i++];
    if (c != '\\') {
      out.push_back(c);
      continue;
    }
    if (i >= content_end) return fail();
    const char esc = src_[i++];
    switch (esc) {
      case '"':  out.push_back('"');  break;
      case '\\': out.push_back('\\'); break;
      case '/':  out.push_back('/');  break;
      case 'b':  out.push_back('\b'); break;
      case 'f':  out.push_back('\f'); break;
      case 'n':  out.push_back('\n'); break;
      case 'r':  out.push_back('\r'); break;
      case 't':  out.push_back('\t'); break;
      case 'u': {
        uint32_t u1 = 0U;
        if (!parse_hex4(src_, i, u1)) return fail();
        i += 4U;
        uint32_t cp = u1;
        if (u1 >= 0xD800U && u1 <= 0xDBFFU) {
          uint32_t u2 = 0U;
          if (i + 6U > content_end || src_[i] != '\\' || src_[i + 1U] != 'u' ||
              !parse_hex4(src_, i + 2U, u2) || u2 < 0xDC00U || u2 > 0xDFFFU) {
            return fail();
          }
          i += 6U;
          cp = 0x10000U + (((u1 - 0xD800U) << 10U) | (u2 - 0xDC00U));
        } else if (u1 >= 0xDC00U && u1 <= 0xDFFFU) {
          return fail();
        }
        append_utf8_cp(cp, out);
        break;
      }
      default:
        return fail();
    }
  }
  return true;
}

bool JsonCursor::decode_escaped_string_bounded(size_t content_start, size_t content_end,
                                               char *dst, size_t cap) noexcept {
  if (dst == nullptr || cap == 0U) return false;
  const size_t max_len = cap - 1U;
  size_t written = 0U;
  bool truncated = false;
  size_t i = content_start;
  while (i < content_end) {
    const char c = src_[i++];
    if (c != '\\') {
      // Validate UTF-8 continuation bytes before grouping multibyte sequences so an invalid
      // raw lead byte immediately before '\' never swallows an escape character.
      const unsigned char lb = static_cast<unsigned char>(c);
      size_t seq_len = 1U;
      if ((lb & 0x80U) == 0x00U) seq_len = 1U;
      else if ((lb & 0xE0U) == 0xC0U) seq_len = 2U;
      else if ((lb & 0xF0U) == 0xE0U) seq_len = 3U;
      else if ((lb & 0xF8U) == 0xF0U) seq_len = 4U;
      const size_t avail = 1U + (content_end - i);
      if (seq_len > avail) {
        seq_len = 1U;
      } else if (seq_len > 1U) {
        for (size_t k = 1U; k < seq_len; ++k) {
          if ((static_cast<unsigned char>(src_[i + k - 1U]) & 0xC0U) != 0x80U) {
            seq_len = 1U;
            break;
          }
        }
      }
      if (!truncated && written + seq_len <= max_len) {
        dst[written++] = c;
        for (size_t k = 1U; k < seq_len; ++k) {
          dst[written++] = src_[i + k - 1U];
        }
      } else {
        truncated = true;  // Latch truncation without clobbering `written` (no uninitialized tail)
      }
      i += (seq_len - 1U);
      continue;
    }
    if (i >= content_end) return fail();
    const char esc = src_[i++];
    char tmp[4];
    size_t n = 0U;
    switch (esc) {
      case '"':  tmp[0] = '"';  n = 1U; break;
      case '\\': tmp[0] = '\\'; n = 1U; break;
      case '/':  tmp[0] = '/';  n = 1U; break;
      case 'b':  tmp[0] = '\b'; n = 1U; break;
      case 'f':  tmp[0] = '\f'; n = 1U; break;
      case 'n':  tmp[0] = '\n'; n = 1U; break;
      case 'r':  tmp[0] = '\r'; n = 1U; break;
      case 't':  tmp[0] = '\t'; n = 1U; break;
      case 'u': {
        uint32_t u1 = 0U;
        if (!parse_hex4(src_, i, u1)) return fail();
        i += 4U;
        uint32_t cp = u1;
        if (u1 >= 0xD800U && u1 <= 0xDBFFU) {
          uint32_t u2 = 0U;
          if (i + 6U > content_end || src_[i] != '\\' || src_[i + 1U] != 'u' ||
              !parse_hex4(src_, i + 2U, u2) || u2 < 0xDC00U || u2 > 0xDFFFU) {
            return fail();
          }
          i += 6U;
          cp = 0x10000U + (((u1 - 0xD800U) << 10U) | (u2 - 0xDC00U));
        } else if (u1 >= 0xDC00U && u1 <= 0xDFFFU) {
          return fail();
        }
        n = encode_utf8_cp(cp, tmp);
        break;
      }
      default:
        return fail();
    }
    if (!truncated && written + n <= max_len) {
      std::memcpy(dst + written, tmp, n);
      written += n;
    } else {
      truncated = true;
    }
  }
  dst[written] = '\0';
  return true;
}

bool JsonCursor::scan_number_raw(std::string_view &raw) noexcept {
  if (error_) return false;
  skip_ws();
  const size_t start = pos_;
  if (pos_ >= src_.size()) return fail();
  if (src_[pos_] == '-') ++pos_;
  if (pos_ >= src_.size()) return fail();
  if (src_[pos_] == '0') {
    ++pos_;
  } else if (src_[pos_] >= '1' && src_[pos_] <= '9') {
    ++pos_;
    while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') ++pos_;
  } else {
    return fail();
  }
  if (pos_ < src_.size() && src_[pos_] == '.') {
    ++pos_;
    if (pos_ >= src_.size() || src_[pos_] < '0' || src_[pos_] > '9') return fail();
    while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') ++pos_;
  }
  if (pos_ < src_.size() && (src_[pos_] == 'e' || src_[pos_] == 'E')) {
    ++pos_;
    if (pos_ < src_.size() && (src_[pos_] == '+' || src_[pos_] == '-')) ++pos_;
    if (pos_ >= src_.size() || src_[pos_] < '0' || src_[pos_] > '9') return fail();
    while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') ++pos_;
  }
  raw = src_.substr(start, pos_ - start);
  return true;
}

bool JsonCursor::enter_object(JsonObjectIter &it) noexcept {
  if (error_) return false;
  skip_ws();
  if (pos_ >= src_.size() || src_[pos_] != '{') return fail();
  ++pos_;
  it.first = true;
  return true;
}

bool JsonCursor::next_key(JsonObjectIter &it, std::string_view &out_key, std::string &scratch) {
  if (error_) return false;
  skip_ws();
  if (pos_ >= src_.size()) return fail();
  if (src_[pos_] == '}') {
    ++pos_;
    return false;
  }
  if (!it.first) {
    if (src_[pos_] != ',') return fail();
    ++pos_;
    skip_ws();
    if (pos_ >= src_.size() || src_[pos_] != '"') return fail();  // Rejects trailing comma
  }
  it.first = false;
  if (!read_string_view(out_key, scratch)) return false;
  skip_ws();
  if (pos_ >= src_.size() || src_[pos_] != ':') return fail();
  ++pos_;
  return true;
}

bool JsonCursor::enter_array(JsonArrayIter &it) noexcept {
  if (error_) return false;
  skip_ws();
  if (pos_ >= src_.size() || src_[pos_] != '[') return fail();
  ++pos_;
  it.first = true;
  return true;
}

bool JsonCursor::next_elem(JsonArrayIter &it) noexcept {
  if (error_) return false;
  skip_ws();
  if (pos_ >= src_.size()) return fail();
  if (src_[pos_] == ']') {
    ++pos_;
    return false;
  }
  if (!it.first) {
    if (src_[pos_] != ',') return fail();
    ++pos_;
    skip_ws();
    if (pos_ >= src_.size() || src_[pos_] == ']') return fail();  // Rejects trailing comma
  }
  it.first = false;
  return true;
}

bool JsonCursor::read_null() noexcept {
  if (error_) return false;
  skip_ws();
  if (src_.substr(pos_, 4U) != "null") return fail();
  pos_ += 4U;
  return true;
}

bool JsonCursor::read_bool(bool &out) noexcept {
  if (error_) return false;
  skip_ws();
  if (src_.substr(pos_, 4U) == "true") {
    pos_ += 4U;
    out = true;
    return true;
  }
  if (src_.substr(pos_, 5U) == "false") {
    pos_ += 5U;
    out = false;
    return true;
  }
  return fail();
}

bool JsonCursor::read_int(int &out) noexcept {
  std::string_view raw;
  if (!scan_number_raw(raw)) return false;
  if (!parse_ascii_int(raw, out)) return fail();
  return true;
}

bool JsonCursor::read_u32(uint32_t &out) noexcept {
  std::string_view raw;
  if (!scan_number_raw(raw)) return false;
  if (!parse_ascii_u32(raw, out)) return fail();
  return true;
}

bool JsonCursor::read_float(float &out) noexcept {
  std::string_view raw;
  if (!scan_number_raw(raw)) return false;
  if (!parse_ascii_float(raw, out)) return fail();
  return true;
}

bool JsonCursor::read_string(std::string &out) {
  size_t s = 0U, e = 0U;
  bool esc = false;
  if (!scan_string_raw(s, e, esc)) return false;
  if (!esc) {
    out.assign(src_.data() + s, e - s);
    return true;
  }
  return decode_escaped_string_to(s, e, out);
}

bool JsonCursor::read_string_sink_(void *ctx,
                                   void (*assign_fn)(void *, const char *, size_t),
                                   void (*prepare_fn)(void *, size_t),
                                   void (*append_fn)(void *, const char *, size_t)) {
  size_t s = 0U, e = 0U;
  bool esc = false;
  if (!scan_string_raw(s, e, esc)) return false;
  if (!esc) {
    assign_fn(ctx, src_.data() + s, e - s);
    return true;
  }
  prepare_fn(ctx, e - s);
  size_t i = s;
  while (i < e) {
    const size_t run_start = i;
    while (i < e && src_[i] != '\\') ++i;
    if (i > run_start) {
      append_fn(ctx, src_.data() + run_start, i - run_start);
    }
    if (i >= e) break;
    ++i;  // skip '\\'
    if (i >= e) return fail();
    const char esc_ch = src_[i++];
    char tmp[4];
    size_t n = 0U;
    switch (esc_ch) {
      case '"':  tmp[0] = '"';  n = 1U; break;
      case '\\': tmp[0] = '\\'; n = 1U; break;
      case '/':  tmp[0] = '/';  n = 1U; break;
      case 'b':  tmp[0] = '\b'; n = 1U; break;
      case 'f':  tmp[0] = '\f'; n = 1U; break;
      case 'n':  tmp[0] = '\n'; n = 1U; break;
      case 'r':  tmp[0] = '\r'; n = 1U; break;
      case 't':  tmp[0] = '\t'; n = 1U; break;
      case 'u': {
        uint32_t u1 = 0U;
        if (!parse_hex4(src_, i, u1)) return fail();
        i += 4U;
        uint32_t cp = u1;
        if (u1 >= 0xD800U && u1 <= 0xDBFFU) {
          uint32_t u2 = 0U;
          if (i + 6U > e || src_[i] != '\\' || src_[i + 1U] != 'u' ||
              !parse_hex4(src_, i + 2U, u2) || u2 < 0xDC00U || u2 > 0xDFFFU) {
            return fail();
          }
          i += 6U;
          cp = 0x10000U + (((u1 - 0xD800U) << 10U) | (u2 - 0xDC00U));
        } else if (u1 >= 0xDC00U && u1 <= 0xDFFFU) {
          return fail();
        }
        n = encode_utf8_cp(cp, tmp);
        break;
      }
      default:
        return fail();
    }
    if (n > 0U) append_fn(ctx, tmp, n);
  }
  return true;
}

bool JsonCursor::read_string_view(std::string_view &out, std::string &scratch) {
  size_t s = 0U, e = 0U;
  bool esc = false;
  if (!scan_string_raw(s, e, esc)) return false;
  if (!esc) {
    out = src_.substr(s, e - s);
    return true;
  }
  if (!decode_escaped_string_to(s, e, scratch)) return false;
  out = scratch;
  return true;
}

bool JsonCursor::read_bounded_cstr(char *dst, size_t cap) noexcept {
  if (dst == nullptr || cap == 0U) return fail();
  size_t s = 0U, e = 0U;
  bool esc = false;
  if (!scan_string_raw(s, e, esc)) {
    dst[0] = '\0';
    return false;
  }
  if (!esc) {
    const std::string_view sv = src_.substr(s, e - s);
    const size_t n = utf8_safe_len(sv, cap - 1U);
    if (n > 0U) std::memcpy(dst, sv.data(), n);
    dst[n] = '\0';
    return true;
  }
  return decode_escaped_string_bounded(s, e, dst, cap);
}

bool JsonCursor::read_string_or_null(std::string &out) {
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

bool JsonCursor::read_string_view_or_null(std::string_view &out, std::string &scratch) {
  const JsonType t = peek_type();
  if (t == JsonType::Null) {
    out = {};
    return read_null();
  }
  if (t == JsonType::String) {
    return read_string_view(out, scratch);
  }
  return fail();
}

bool JsonCursor::read_bounded_cstr_or_null(char *dst, size_t cap) noexcept {
  if (dst == nullptr || cap == 0U) return fail();
  const JsonType t = peek_type();
  if (t == JsonType::Null) {
    dst[0] = '\0';
    return read_null();
  }
  if (t == JsonType::String) {
    return read_bounded_cstr(dst, cap);
  }
  dst[0] = '\0';
  return fail();
}

bool JsonCursor::read_int_or(int &out, int fallback) noexcept {
  const JsonType t = peek_type();
  if (t == JsonType::Null) {
    out = fallback;
    return read_null();
  }
  if (t == JsonType::Number) {
    std::string_view raw;
    if (!scan_number_raw(raw)) return false;
    int v = fallback;
    out = parse_ascii_int(raw, v) ? v : fallback;
    return true;
  }
  if (t == JsonType::String) {
    size_t s = 0U, e = 0U;
    bool esc = false;
    if (!scan_string_raw(s, e, esc)) return false;
    if (esc || s == e) {
      out = fallback;
      return true;
    }
    int v = fallback;
    out = parse_ascii_int(src_.substr(s, e - s), v) ? v : fallback;
    return true;
  }
  if (t == JsonType::Bool) {
    bool b = false;
    if (!read_bool(b)) return false;
    out = b ? 1 : 0;
    return true;
  }
  return fail();
}

bool JsonCursor::read_u32_or(uint32_t &out, uint32_t fallback) noexcept {
  const JsonType t = peek_type();
  if (t == JsonType::Null) {
    out = fallback;
    return read_null();
  }
  if (t == JsonType::Number) {
    std::string_view raw;
    if (!scan_number_raw(raw)) return false;
    uint32_t v = fallback;
    out = parse_ascii_u32(raw, v) ? v : fallback;
    return true;
  }
  if (t == JsonType::String) {
    size_t s = 0U, e = 0U;
    bool esc = false;
    if (!scan_string_raw(s, e, esc)) return false;
    if (esc || s == e) {
      out = fallback;
      return true;
    }
    uint32_t v = fallback;
    out = parse_ascii_u32(src_.substr(s, e - s), v) ? v : fallback;
    return true;
  }
  return fail();
}

bool JsonCursor::read_float_or(float &out, float fallback) noexcept {
  const JsonType t = peek_type();
  if (t == JsonType::Null) {
    out = fallback;
    return read_null();
  }
  if (t == JsonType::Number) {
    std::string_view raw;
    if (!scan_number_raw(raw)) return false;
    float v = fallback;
    out = parse_ascii_float(raw, v) ? v : fallback;
    return true;
  }
  if (t == JsonType::String) {
    size_t s = 0U, e = 0U;
    bool esc = false;
    if (!scan_string_raw(s, e, esc)) return false;
    if (esc || s == e) {
      out = fallback;
      return true;
    }
    float v = fallback;
    out = parse_ascii_float(src_.substr(s, e - s), v) ? v : fallback;
    return true;
  }
  return fail();
}

bool JsonCursor::read_bool_or(bool &out, bool fallback) noexcept {
  const JsonType t = peek_type();
  if (t == JsonType::Null) {
    out = fallback;
    return read_null();
  }
  if (t == JsonType::Bool) {
    return read_bool(out);
  }
  if (t == JsonType::Number) {
    std::string_view raw;
    if (!scan_number_raw(raw)) return false;
    int v = 0;
    out = parse_ascii_int(raw, v) ? (v != 0) : fallback;
    return true;
  }
  if (t == JsonType::String) {
    size_t s = 0U, e = 0U;
    bool esc = false;
    if (!scan_string_raw(s, e, esc)) return false;
    if (esc) {
      out = fallback;
      return true;
    }
    const std::string_view sv = src_.substr(s, e - s);
    if (sv == "1" || sv == "true" || sv == "True" || sv == "on") {
      out = true;
    } else if (sv == "0" || sv == "false" || sv == "False" || sv == "off" || sv.empty()) {
      out = false;
    } else {
      out = fallback;
    }
    return true;
  }
  return fail();
}

bool JsonCursor::read_scalar_as_sv(std::string_view &out, std::string &scratch) {
  const JsonType t = peek_type();
  if (t == JsonType::String) {
    return read_string_view(out, scratch);
  }
  if (t == JsonType::Null) {
    out = {};
    return read_null();
  }
  if (t == JsonType::Bool) {
    bool b = false;
    if (!read_bool(b)) return false;
    out = b ? std::string_view("1") : std::string_view("0");
    return true;
  }
  if (t == JsonType::Number) {
    return scan_number_raw(out);
  }
  return fail();
}

bool JsonCursor::read_scalar_as_string(std::string &out) {
  std::string_view sv;
  std::string scratch;
  if (!read_scalar_as_sv(sv, scratch)) return false;
  if (sv.data() == scratch.data() && !scratch.empty()) {
    out = std::move(scratch);
  } else {
    out.assign(sv.data(), sv.size());
  }
  return true;
}

bool JsonCursor::skip_value() noexcept {
  if (error_) return false;
  struct Frame {
    bool is_object;
    bool first;
  };
  Frame stack[kMaxNestingDepth]{};
  size_t depth = 0U;

  bool need_value = true;
  for (;;) {
    if (need_value) {
      skip_ws();
      if (pos_ >= src_.size()) return fail();
      const char c = src_[pos_];
      if (c == '{') {
        if (depth >= kMaxNestingDepth) return fail();
        ++pos_;
        stack[depth++] = Frame{true, true};
        need_value = false;
      } else if (c == '[') {
        if (depth >= kMaxNestingDepth) return fail();
        ++pos_;
        stack[depth++] = Frame{false, true};
        need_value = false;
      } else if (c == '"') {
        size_t s = 0U, e = 0U;
        bool esc = false;
        if (!scan_string_raw(s, e, esc)) return false;
        need_value = false;
      } else if (c == 't' || c == 'f') {
        bool b = false;
        if (!read_bool(b)) return false;
        need_value = false;
      } else if (c == 'n') {
        if (!read_null()) return false;
        need_value = false;
      } else if (c == '-' || (c >= '0' && c <= '9')) {
        std::string_view raw;
        if (!scan_number_raw(raw)) return false;
        need_value = false;
      } else {
        return fail();
      }
      if (depth == 0U) return true;
    } else {
      Frame &top = stack[depth - 1U];
      skip_ws();
      if (pos_ >= src_.size()) return fail();
      if (top.is_object) {
        if (src_[pos_] == '}') {
          ++pos_;
          --depth;
          if (depth == 0U) return true;
          continue;
        }
        if (!top.first) {
          if (src_[pos_] != ',') return fail();
          ++pos_;
          skip_ws();
          if (pos_ >= src_.size() || src_[pos_] != '"') return fail();
        }
        top.first = false;
        size_t ks = 0U, ke = 0U;
        bool kesc = false;
        if (!scan_string_raw(ks, ke, kesc)) return false;
        skip_ws();
        if (pos_ >= src_.size() || src_[pos_] != ':') return fail();
        ++pos_;
        need_value = true;
      } else {
        if (src_[pos_] == ']') {
          ++pos_;
          --depth;
          if (depth == 0U) return true;
          continue;
        }
        if (!top.first) {
          if (src_[pos_] != ',') return fail();
          ++pos_;
          skip_ws();
          if (pos_ >= src_.size() || src_[pos_] == ']') return fail();
        }
        top.first = false;
        need_value = true;
      }
    }
  }
}

bool JsonCursor::read_raw_value(std::string_view &out) noexcept {
  if (error_) return false;
  skip_ws();
  const size_t start = pos_;
  if (!skip_value()) return false;
  out = src_.substr(start, pos_ - start);
  return true;
}

// ------------------------------------------------------------------------------
// JsonWriter
// ------------------------------------------------------------------------------
void JsonWriter::before_value() {
  if (after_key_) {
    after_key_ = false;
    return;
  }
  if (depth_ > 0U && depth_ <= 32U) {
    const uint32_t bit = 1U << (depth_ - 1U);
    if ((need_comma_mask_ & bit) != 0U) {
      out_.push_back(',');
    } else {
      need_comma_mask_ |= bit;
    }
  }
}

void JsonWriter::begin_object() {
  before_value();
  out_.push_back('{');
  if (depth_ < 32U) {
    need_comma_mask_ &= ~(1U << depth_);
  }
  ++depth_;
}

void JsonWriter::end_object() {
  if (depth_ > 0U) --depth_;
  after_key_ = false;
  out_.push_back('}');
}

void JsonWriter::begin_array() {
  before_value();
  out_.push_back('[');
  if (depth_ < 32U) {
    need_comma_mask_ &= ~(1U << depth_);
  }
  ++depth_;
}

void JsonWriter::end_array() {
  if (depth_ > 0U) --depth_;
  after_key_ = false;
  out_.push_back(']');
}

void JsonWriter::key(std::string_view k) {
  if (depth_ > 0U && depth_ <= 32U) {
    const uint32_t bit = 1U << (depth_ - 1U);
    if ((need_comma_mask_ & bit) != 0U) {
      out_.push_back(',');
    } else {
      need_comma_mask_ |= bit;
    }
  }
  out_.push_back('"');
  append_json_escaped(out_, k);
  out_ += "\":";
  after_key_ = true;
}

void JsonWriter::val_str(std::string_view s) {
  before_value();
  out_.push_back('"');
  append_json_escaped(out_, s);
  out_.push_back('"');
}

void JsonWriter::val_int(int64_t v) {
  before_value();
  char buf[32];
  const auto [ptr, ec] = std::to_chars(buf, buf + sizeof(buf), v, 10);
  if (ec == std::errc{}) {
    out_.append(buf, static_cast<size_t>(ptr - buf));
  } else {
    out_.push_back('0');
  }
}

void JsonWriter::val_u32(uint32_t v) {
  before_value();
  char buf[16];
  const auto [ptr, ec] = std::to_chars(buf, buf + sizeof(buf), v, 10);
  if (ec == std::errc{}) {
    out_.append(buf, static_cast<size_t>(ptr - buf));
  } else {
    out_.push_back('0');
  }
}

void JsonWriter::val_bool(bool b) {
  before_value();
  out_ += (b ? "true" : "false");
}

void JsonWriter::val_null() {
  before_value();
  out_ += "null";
}

void JsonWriter::val_raw(std::string_view raw_json) {
  before_value();
  out_.append(raw_json.data(), raw_json.size());
}

// ------------------------------------------------------------------------------
// Protocol v1 JSON Envelope Parser: {"v":1,"e":<epoch>,"r":<rev>,"d":{...}}
// ------------------------------------------------------------------------------
bool parse_proto_json_envelope(std::string_view payload,
                               int expected_version,
                               uint32_t &out_epoch,
                               uint32_t &out_rev,
                               std::string_view &out_data_obj) noexcept {
  out_epoch = 0U;
  out_rev = 0U;
  out_data_obj = {};
  if (payload.empty()) return false;

  JsonCursor cur(payload);
  JsonObjectIter obj{};
  if (!cur.enter_object(obj)) return false;

  int ver = -1;
  bool has_v = false;
  bool has_e = false;
  bool has_r = false;
  bool has_d = false;
  std::string_view key;
  std::string key_scratch;
  while (cur.next_key(obj, key, key_scratch)) {
    if (key == "v") {
      if (!cur.read_int(ver)) return false;
      has_v = true;
    } else if (key == "e") {
      if (!cur.read_u32(out_epoch)) return false;
      has_e = true;
    } else if (key == "r") {
      if (!cur.read_u32(out_rev)) return false;
      has_r = true;
    } else if (key == "d") {
      if (cur.peek_type() != JsonType::Object) return false;
      if (!cur.read_raw_value(out_data_obj)) return false;
      has_d = true;
    } else {
      if (!cur.skip_value()) return false;
    }
  }
  if (!cur.ok() || !cur.at_end()) return false;
  return has_v && has_e && has_r && has_d &&
         ver == expected_version && out_epoch > 0U && out_rev > 0U;
}

}  // namespace latter_core
