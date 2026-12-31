#include "test_harness.h"

namespace latter_test {

namespace {

void test_json_scalars_and_strings() {
  using namespace latter_core;

  // Zero-copy unescaped string fast path
  {
    const std::string src = R"("hello world")";
    JsonCursor cur(src);
    std::string_view sv;
    std::string scratch;
    LATTER_CHECK(cur.peek_type() == JsonType::String);
    LATTER_CHECK(cur.read_string_view(sv, scratch));
    LATTER_CHECK(sv == "hello world");
    LATTER_CHECK(sv.data() == src.data() + 1);  // Zero-copy view into src
    LATTER_CHECK(scratch.empty());
    LATTER_CHECK(cur.at_end());
  }

  // Escapes, BMP Unicode, and UTF-16 surrogate pairs (😀 = U+1F600 = \uD83D\uDE00)
  {
    const std::string src = R"("a\"b\\c\/d\b\f\n\r\t\u00e9\u2014\uD83D\uDE00")";
    JsonCursor cur(src);
    std::string out;
    LATTER_CHECK(cur.read_string(out));
    LATTER_CHECK(out == "a\"b\\c/d\b\f\n\r\t\xC3\xA9\xE2\x80\x94\xF0\x9F\x98\x80");
    LATTER_CHECK(cur.at_end());
  }

  // Bounded UTF-8 safe decode without splitting multi-byte codepoints
  {
    const std::string src = R"("A\u2014B")";  // 'A' (1B) + '—' (3B) + 'B' (1B)
    char buf4[4]{};
    JsonCursor c1(src);
    LATTER_CHECK(c1.read_bounded_cstr(buf4));  // cap=4 -> max 3 bytes: cannot fit 'A' + 3B '—', so stops cleanly at "A"
    LATTER_CHECK(std::string_view(buf4) == "A");
    LATTER_CHECK(c1.at_end());

    char buf5[5]{};
    JsonCursor c2(src);
    LATTER_CHECK(c2.read_bounded_cstr(buf5));  // cap=5 -> max 4 bytes: fits "A—" exactly
    LATTER_CHECK(std::string_view(buf5) == "A\xE2\x80\x94");
    LATTER_CHECK(c2.at_end());
  }

  // Numbers, booleans, null
  {
    JsonCursor cur(R"([0, -42, 4294967295, 3.125, -1.5e2, true, false, null])");
    JsonArrayIter arr{};
    LATTER_CHECK(cur.enter_array(arr));
    int i0 = -1, i1 = 0;
    uint32_t u2 = 0U;
    float f3 = 0.0f, f4 = 0.0f;
    bool b5 = false, b6 = true;
    LATTER_CHECK(cur.next_elem(arr) && cur.read_int(i0) && i0 == 0);
    LATTER_CHECK(cur.next_elem(arr) && cur.read_int(i1) && i1 == -42);
    LATTER_CHECK(cur.next_elem(arr) && cur.read_u32(u2) && u2 == 4294967295U);
    LATTER_CHECK(cur.next_elem(arr) && cur.read_float(f3) && std::fabs(f3 - 3.125f) < 1e-5f);
    LATTER_CHECK(cur.next_elem(arr) && cur.read_float(f4) && std::fabs(f4 - (-150.0f)) < 1e-4f);
    LATTER_CHECK(cur.next_elem(arr) && cur.read_bool(b5) && b5);
    LATTER_CHECK(cur.next_elem(arr) && cur.read_bool(b6) && !b6);
    LATTER_CHECK(cur.next_elem(arr) && cur.read_null());
    LATTER_CHECK(!cur.next_elem(arr) && cur.ok() && cur.at_end());
  }

  // Tolerant scalar helpers
  {
    JsonCursor cur(R"({"n":null,"s":"75","f":72.5,"b":"on","k":123})");
    JsonObjectIter obj{};
    LATTER_CHECK(cur.enter_object(obj));
    std::string_view key, sv;
    std::string scratch;
    int iv = 0;
    float fv = 0.0f;
    bool bv = false;
    while (cur.next_key(obj, key, scratch)) {
      if (key == "n") {
        LATTER_CHECK(cur.read_int_or(iv, 99) && iv == 99);
      } else if (key == "s") {
        LATTER_CHECK(cur.read_int_or(iv, 0) && iv == 75);
      } else if (key == "f") {
        LATTER_CHECK(cur.read_float_or(fv, NAN) && std::fabs(fv - 72.5f) < 1e-5f);
      } else if (key == "b") {
        LATTER_CHECK(cur.read_bool_or(bv, false) && bv);
      } else if (key == "k") {
        LATTER_CHECK(cur.read_scalar_as_sv(sv, scratch) && sv == "123");
      }
    }
    LATTER_CHECK(cur.ok() && cur.at_end());
  }
}

void test_json_envelope_and_writer_roundtrip() {
  using namespace latter_core;

  // Writer -> Envelope -> Cursor round-trip with arbitrary key ordering & extra future fields
  std::string out;
  {
    JsonWriter w(out);
    w.begin_object();
    w.kv_raw("future_nested", R"({"arr":[1,{"x":"y"},true,null]})");
    w.kv_u32("r", 17U);
    w.kv_int("v", 1);
    w.key("d");
    w.begin_object();
    w.kv_str("area_name", "Living | Area; \"Main\" \\ 1");
    w.kv_int("lights_on", 3);
    w.kv_bool("active", true);
    w.key("items");
    w.begin_array();
    w.val_str("one");
    w.val_int(2);
    w.val_null();
    w.end_array();
    w.end_object();
    w.kv_u32("e", 998877U);
    w.end_object();
  }

  uint32_t epoch = 0U, rev = 0U;
  std::string_view data_obj;
  LATTER_CHECK(parse_proto_json_envelope(out, 1, epoch, rev, data_obj));
  LATTER_CHECK(epoch == 998877U);
  LATTER_CHECK(rev == 17U);

  JsonCursor dcur(data_obj);
  JsonObjectIter dobj{};
  LATTER_CHECK(dcur.enter_object(dobj));
  std::string_view k;
  std::string scratch, area_name;
  int lights = 0;
  bool active = false;
  int arr_count = 0;
  while (dcur.next_key(dobj, k, scratch)) {
    if (k == "area_name") {
      LATTER_CHECK(dcur.read_string(area_name));
    } else if (k == "lights_on") {
      LATTER_CHECK(dcur.read_int(lights));
    } else if (k == "active") {
      LATTER_CHECK(dcur.read_bool(active));
    } else if (k == "items") {
      JsonArrayIter ait{};
      LATTER_CHECK(dcur.enter_array(ait));
      while (dcur.next_elem(ait)) {
        LATTER_CHECK(dcur.skip_value());
        ++arr_count;
      }
    } else {
      LATTER_CHECK(dcur.skip_value());
    }
  }
  LATTER_CHECK(dcur.ok() && dcur.at_end());
  LATTER_CHECK(area_name == "Living | Area; \"Main\" \\ 1");
  LATTER_CHECK(lights == 3 && active && arr_count == 3);
}

void test_json_malformed_and_fuzz() {
  using namespace latter_core;

  // Strict RFC 8259 rejection vectors
  static constexpr const char *kBadInputs[] = {
      "",
      "   ",
      "{",
      "}",
      "[",
      "]",
      R"({"a":1,})",         // trailing comma in object
      R"([1,2,])",           // trailing comma in array
      R"({"a" 1})",          // missing colon
      R"({1:2})",            // non-string key
      R"({"a":01})",         // leading zero
      R"({"a":+1})",         // leading plus
      R"({"a":1.})",         // trailing dot
      R"({"a":1e})",         // incomplete exponent
      R"({"a":NaN})",        // non-RFC NaN
      R"({"a":Infinity})",   // non-RFC Infinity
      R"({"a":"unterm)",     // unterminated string
      "{\"a\":\"raw\nctrl\"}",  // raw newline inside string
      R"({"a":"\x20"})",     // invalid escape
      R"({"a":"\u123"})",    // short unicode escape
      R"({"a":"\uD800"})",   // lone high surrogate
      R"({"a":"\uDC00"})",   // lone low surrogate
      R"({"a":"\uD83D\u0041"})",  // high surrogate followed by non-low surrogate
      R"({"a":tru})",        // truncated true
      R"({"a":nul})",        // truncated null
      R"({"a":1} trailing)", // trailing garbage
  };
  for (const char *bad : kBadInputs) {
    JsonCursor cur(bad);
    const bool valid = cur.skip_value() && cur.ok() && cur.at_end();
    LATTER_CHECK(!valid);
  }

  // Nesting depth limit (max 16 -> depth 17 must fail cleanly without stack overflow)
  {
    std::string deep16(16U, '[');
    deep16.append(16U, ']');
    JsonCursor c16(deep16);
    LATTER_CHECK(c16.skip_value() && c16.ok() && c16.at_end());

    std::string deep17(17U, '[');
    deep17.append(17U, ']');
    JsonCursor c17(deep17);
    LATTER_CHECK(!c17.skip_value() && !c17.ok());
  }

  // Envelope rejection cases
  {
    uint32_t e = 0U, r = 0U;
    std::string_view d;
    LATTER_CHECK(!parse_proto_json_envelope(R"({"v":2,"e":1,"r":1,"d":{}})", 1, e, r, d));
    LATTER_CHECK(!parse_proto_json_envelope(R"({"v":1,"e":0,"r":1,"d":{}})", 1, e, r, d));
    LATTER_CHECK(!parse_proto_json_envelope(R"({"v":1,"e":1,"r":0,"d":{}})", 1, e, r, d));
    LATTER_CHECK(!parse_proto_json_envelope(R"({"v":1,"e":1,"r":1,"d":[]})", 1, e, r, d));
    LATTER_CHECK(!parse_proto_json_envelope(R"({"v":1,"e":1,"r":1})", 1, e, r, d));
    LATTER_CHECK(!parse_proto_json_envelope(R"({"v":1,"e":1,"r":1,"d":{}}x)", 1, e, r, d));
  }

  // Deterministic PRNG byte-mutation fuzzing under ASan/UBSan (must never crash, hang, or OOB)
  uint32_t seed = 0xC0FFEE11U;
  auto next_u32 = [&seed]() noexcept -> uint32_t {
    seed ^= seed << 13U;
    seed ^= seed >> 17U;
    seed ^= seed << 5U;
    return seed;
  };
  static constexpr const char kAlphabet[] = "{}[]:,\"\\0123456789-+.eEtfnualsr \t\n\x01\x1f|;uD83DE00";
  std::string fuzz;
  for (int iter = 0; iter < 4000; ++iter) {
    const size_t len = next_u32() % 96U;
    fuzz.resize(len);
    for (size_t i = 0U; i < len; ++i) {
      fuzz[i] = kAlphabet[next_u32() % (sizeof(kAlphabet) - 1U)];
    }
    JsonCursor cur(fuzz);
    (void)cur.skip_value();
    uint32_t e = 0U, r = 0U;
    std::string_view d;
    (void)parse_proto_json_envelope(fuzz, 1, e, r, d);
  }

  // H-9: parse_ascii_int must reject out-of-range float literals (2147483648.0 / 2147483647.9)
  {
    int iv = 0;
    {
      JsonCursor c("2147483648.0");
      LATTER_CHECK(!c.read_int(iv));
    }
    {
      JsonCursor c("2147483647.9");
      LATTER_CHECK(!c.read_int(iv));
    }
    {
      JsonCursor c("-2147483649.0");
      LATTER_CHECK(!c.read_int(iv));
    }
    {
      JsonCursor c("2147483647.0");
      LATTER_CHECK(c.read_int(iv) && iv == 2147483647);
    }
    {
      JsonCursor c("-2147483648.0");
      LATTER_CHECK(c.read_int(iv) && iv == (-2147483647 - 1));
    }
  }

  // H-8: decode_escaped_string_bounded must never leave uninitialized tail on multibyte truncation
  //      and must not let an invalid UTF-8 lead byte swallow a following backslash escape.
  {
    char dirty[8];
    std::memset(dirty, 0xAA, sizeof(dirty));
    // "ab\xE2\x9C\x93" (2 ASCII + 3-byte UTF-8 checkmark) into cap=5 (max_len=4) must stop at "ab\0"
    JsonCursor c("\"ab\xE2\x9C\x93z\"");
    LATTER_CHECK(c.read_bounded_cstr(dirty, 5U));
    LATTER_CHECK(std::strcmp(dirty, "ab") == 0);

    // Invalid lead byte 0xC3 followed by \" must preserve the escaped quote without swallowing '\'
    char out2[16];
    std::memset(out2, 0xAA, sizeof(out2));
    JsonCursor c2("\"\xC3\\\"ok\"");
    LATTER_CHECK(c2.read_bounded_cstr(out2, 13U));
    LATTER_CHECK(std::string_view(out2) == "\xC3\"ok");
  }

  // M-3: malformed single-frame payload must NOT poison (epoch, rev) for a subsequent valid retry
  {
    reset_all_proto_rev_guards();
    weather_state() = WeatherState{};
    // Malformed data object (temperature is an object, causing parse failure) with e=7, r=3
    LATTER_CHECK(!parse_proto_weather_payload(R"({"v":1,"e":7,"r":3,"d":{"temperature":{}}})"));
    // Valid retry with the SAME (e=7, r=3) must now succeed!
    LATTER_CHECK(parse_proto_weather_payload(
        R"({"v":1,"e":7,"r":3,"d":{"temperature":72.5,"condition":"sunny","sun_state":"above_horizon"}})"));
    LATTER_CHECK(weather_state().condition == "sunny");
    reset_all_proto_rev_guards();
  }
}

}  // namespace

void run_json_fuzz_tests() {
  test_json_scalars_and_strings();
  test_json_envelope_and_writer_roundtrip();
  test_json_malformed_and_fuzz();
}

}  // namespace latter_test
