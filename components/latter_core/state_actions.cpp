#if __has_include("state/device_runtime_state.h")
#include "state/device_runtime_state.h"
#include "latter_rpc.h"
#else
#include "../../include/state/device_runtime_state.h"
#include "../../include/latter_rpc.h"
#endif

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace latter_core {

int parse_calendar_sources_meta(std::string_view raw,
                                CalendarSourceMeta *out,
                                int max_out) noexcept {
  if (raw.empty() || out == nullptr || max_out <= 0) return 0;
  const int cap = std::min(max_out, kMaxCalendarSources);
  JsonCursor cur(raw);
  JsonArrayIter arr{};
  if (!cur.enter_array(arr)) return 0;
  int count = 0;
  std::string key_scratch;
  while (cur.next_elem(arr) && count < cap) {
    if (cur.peek_type() != JsonType::Object) {
      if (!cur.skip_value()) break;
      continue;
    }
    JsonObjectIter obj{};
    if (!cur.enter_object(obj)) break;
    CalendarSourceMeta item{};
    int ci = count;
    std::string_view key;
    bool ok = true;
    while (cur.next_key(obj, key, key_scratch)) {
      if (key == "id") {
        ok = cur.read_bounded_cstr_or_null(item.entity_id);
      } else if (key == "l") {
        ok = cur.read_bounded_cstr_or_null(item.label);
      } else if (key == "ci") {
        ok = cur.read_int_or(ci, count);
      } else if (key == "cc") {
        ok = cur.read_bool_or(item.can_create, false);
      } else if (key == "cd") {
        ok = cur.read_bool_or(item.can_delete, false);
      } else {
        ok = cur.skip_value();
      }
      if (!ok) break;
    }
    if (!ok || !cur.ok()) break;
    if (item.entity_id[0] == '\0') continue;
    if (item.label[0] == '\0') copy_bounded_cstr(item.label, item.entity_id);
    item.color_idx = static_cast<uint8_t>(std::clamp(ci, 0, 5));
    out[count++] = item;
  }
  return count;
}

#if defined(__GNUC__) || defined(__clang__)
__attribute__((noinline))
#endif
int collect_writable_calendar_sources(std::string_view raw,
                                      CalendarSourceMeta *out,
                                      int *out_source_indices,
                                      int max_out) noexcept {
  if (raw.empty() || max_out <= 0) return 0;
  CalendarSourceMeta all[kMaxCalendarSources]{};
  const int n = parse_calendar_sources_meta(raw, all, kMaxCalendarSources);
  int wcnt = 0;
  for (int i = 0; i < n && wcnt < max_out; ++i) {
    if (!all[i].can_create) continue;
    if (out != nullptr) out[wcnt] = all[i];
    if (out_source_indices != nullptr) out_source_indices[wcnt] = i;
    ++wcnt;
  }
  return wcnt;
}

int parse_calendar_locations_catalog(std::string_view raw,
                                     std::string *out,
                                     int max_out) {
  if (raw.empty() || out == nullptr || max_out <= 0) return 0;
  const int cap = std::min(max_out, kMaxCalendarLocations);
  JsonCursor cur(raw);
  JsonArrayIter arr{};
  if (!cur.enter_array(arr)) return 0;
  int count = 0;
  std::string tmp;
  while (cur.next_elem(arr) && count < cap) {
    if (cur.peek_type() != JsonType::String) {
      if (!cur.skip_value()) break;
      continue;
    }
    if (!cur.read_string(tmp)) break;
    const std::string_view cleaned = trim_ascii_ws(tmp);
    if (!cleaned.empty()) {
      out[count++] = std::string(cleaned);
    }
  }
  return count;
}

namespace {

int parse_summary_weekday_sun0(std::string_view tok) noexcept {
  static constexpr const char *kDays[7] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
  for (int i = 0; i < 7; ++i) {
    if (eq_ascii_ci_sv(tok, kDays[i])) return i;
  }
  return -1;
}

int parse_summary_month_1to12(std::string_view tok) noexcept {
  static constexpr const char *kMonths[12] = {
      "JAN", "FEB", "MAR", "APR", "MAY", "JUN",
      "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"};
  for (int i = 0; i < 12; ++i) {
    if (eq_ascii_ci_sv(tok, kMonths[i])) return i + 1;
  }
  return 0;
}

int16_t parse_summary_hhmm(std::string_view tok) noexcept {
  const size_t colon = tok.find(':');
  if (colon == std::string_view::npos || colon == 0U || colon + 2U > tok.size()) return -1;
  const int hh = proto_parse_int(tok.substr(0, colon), -1);
  const int mm = proto_parse_int(tok.substr(colon + 1U, 2U), -1);
  if (hh < 0 || hh > 23 || mm < 0 || mm > 59) return -1;
  return static_cast<int16_t>(hh * 60 + mm);
}

void parse_summary_time_label(std::string_view raw_time,
                              int32_t today_ymd,
                              bool is_all_day,
                              int32_t &out_ymd,
                              int16_t &out_start_min) noexcept {
  out_ymd = today_ymd;
  out_start_min = -1;
  std::string_view sv = trim_ascii_ws(raw_time);
  if (sv.empty()) return;

  std::string_view toks[4]{};
  size_t ntok = 0U;
  size_t pos = 0U;
  while (pos < sv.size() && ntok < 4U) {
    while (pos < sv.size() && (sv[pos] == ' ' || sv[pos] == '\t')) ++pos;
    if (pos >= sv.size()) break;
    const size_t start = pos;
    while (pos < sv.size() && sv[pos] != ' ' && sv[pos] != '\t') ++pos;
    toks[ntok++] = sv.substr(start, pos - start);
  }
  if (ntok == 0U) return;

  size_t time_idx = 1U;
  if (eq_ascii_ci_sv(toks[0], "TODAY")) {
    out_ymd = today_ymd;
  } else if (eq_ascii_ci_sv(toks[0], "TOM") || eq_ascii_ci_sv(toks[0], "TOMORROW")) {
    out_ymd = add_days_ymd(today_ymd, 1);
  } else {
    const int wd = parse_summary_weekday_sun0(toks[0]);
    if (wd >= 0) {
      const int today_wd = weekday_sun0_from_ymd(today_ymd);
      const int delta = (wd - today_wd + 7) % 7;
      out_ymd = add_days_ymd(today_ymd, delta);
    } else {
      const int mo = parse_summary_month_1to12(toks[0]);
      if (mo >= 1 && ntok >= 2U) {
        const int dy = proto_parse_int(toks[1], 0);
        int ty = 2026, tm = 1, td = 1;
        (void)split_ymd(today_ymd, ty, tm, td);
        if (dy >= 1 && dy <= days_in_month(ty, mo)) {
          int32_t cand = make_ymd(ty, mo, dy);
          if (days_between_ymd(today_ymd, cand) < -60) {
            const int ny = ty + 1;
            const int ndy = std::min(dy, days_in_month(ny, mo));
            cand = make_ymd(ny, mo, ndy);
          }
          out_ymd = cand;
        }
        time_idx = 2U;
      } else {
        time_idx = 0U;
      }
    }
  }

  if (!is_all_day) {
    for (size_t i = time_idx; i < ntok; ++i) {
      const int16_t mins = parse_summary_hhmm(toks[i]);
      if (mins >= 0) {
        out_start_min = mins;
        break;
      }
    }
  }
}

}  // namespace

// Populates up to `kMaxCalendarSummaryPreviewEvents` preview cards from `calendar_state().summary`
// into PSRAM/heap scratch (`< 256 B` stack, zero mutation of `calendar_window_store()`).
int populate_calendar_summary_preview(
    std::string_view summary,
    int32_t today_ymd,
    CalendarWindowEvent *out_events,
    int max_out) noexcept {
  if (summary.empty() || out_events == nullptr || max_out <= 0) return 0;
  const int cap = std::min(max_out, kMaxCalendarSummaryPreviewEvents);
  JsonCursor cur(summary);
  JsonArrayIter arr{};
  if (!cur.enter_array(arr)) return 0;
  int count = 0;
  std::string key_scratch, time_str;
  while (cur.next_elem(arr) && count < cap) {
    if (cur.peek_type() != JsonType::Object) {
      if (!cur.skip_value()) break;
      continue;
    }
    JsonObjectIter obj{};
    if (!cur.enter_object(obj)) break;
    auto &dst = out_events[count];
    dst.reset_in_place();
    time_str.clear();
    bool all_day = false;
    std::string_view key;
    bool ok = true;
    while (cur.next_key(obj, key, key_scratch)) {
      if (key == "t") {
        ok = cur.read_string_or_null(time_str);
      } else if (key == "ti") {
        ok = cur.read_bounded_cstr_or_null(dst.title);
      } else if (key == "l") {
        ok = cur.read_bounded_cstr_or_null(dst.location);
      } else if (key == "ad") {
        ok = cur.read_bool_or(all_day, false);
      } else {
        ok = cur.skip_value();
      }
      if (!ok) break;
    }
    if (!ok || !cur.ok()) break;
    int32_t ev_ymd = today_ymd;
    int16_t ev_min = -1;
    parse_summary_time_label(time_str, today_ymd, all_day, ev_ymd, ev_min);
    dst.start_ymd = ev_ymd;
    dst.end_ymd = ev_ymd;
    dst.start_min = ev_min;
    dst.end_min = -1;
    dst.all_day = all_day ? 1U : 0U;
    if (dst.title[0] == '\0') copy_bounded_cstr(dst.title, "Event");
    ++count;
  }
  return count;
}

bool parse_calendar_window_event_record(std::string_view rec, CalendarWindowEvent &out) noexcept {
  if (rec.empty()) return false;
  JsonCursor cur(rec);
  JsonObjectIter obj{};
  if (!cur.enter_object(obj)) return false;
  out.reset_in_place();
  char start_iso[16]{};
  char end_iso[16]{};
  int sm = -1, em = -1, ci = 0;
  bool ad = false;
  std::string_view key;
  std::string key_scratch;
  while (cur.next_key(obj, key, key_scratch)) {
    bool ok = true;
    if (key == "s") {
      ok = cur.read_bounded_cstr_or_null(start_iso);
    } else if (key == "e") {
      ok = cur.read_bounded_cstr_or_null(end_iso);
    } else if (key == "sm") {
      ok = cur.read_int_or(sm, -1);
    } else if (key == "em") {
      ok = cur.read_int_or(em, -1);
    } else if (key == "ad") {
      ok = cur.read_bool_or(ad, false);
    } else if (key == "ci") {
      ok = cur.read_int_or(ci, 0);
    } else if (key == "u") {
      ok = cur.read_bounded_cstr_or_null(out.uid);
    } else if (key == "r") {
      ok = cur.read_bounded_cstr_or_null(out.recurrence_id);
    } else if (key == "t") {
      ok = cur.read_bounded_cstr_or_null(out.title);
    } else if (key == "l") {
      ok = cur.read_bounded_cstr_or_null(out.location);
    } else if (key == "d") {
      ok = cur.read_bounded_cstr_or_null(out.description);
    } else {
      ok = cur.skip_value();
    }
    if (!ok) return false;
  }
  if (!cur.ok()) return false;
  const int32_t s_ymd = parse_ymd_iso(start_iso);
  if (s_ymd == 0) return false;
  int32_t e_ymd = parse_ymd_iso(end_iso);
  if (e_ymd < s_ymd) e_ymd = s_ymd;
  out.start_ymd = s_ymd;
  out.end_ymd = e_ymd;
  out.start_min = static_cast<int16_t>(std::clamp(sm, -1, 1439));
  out.end_min = static_cast<int16_t>(std::clamp(em, -1, 1440));
  out.all_day = ad ? 1U : 0U;
  out.cal_idx = static_cast<uint8_t>(std::clamp(ci, 0, 7));
  if (out.title[0] == '\0') copy_bounded_cstr(out.title, "Event");
  return true;
}

bool apply_calendar_view_action(int req_id,
                                int push_seq,
                                int chunk_index,
                                int chunk_count,
                                std::string_view window_start,
                                std::string_view window_end,
                                std::string_view events,
                                CalendarWindowStore &store,
                                DeviceRuntimeState &rs) {
  if (!latter_rpc::accept_req_id(latter_rpc::SlotChannel::CALENDAR, req_id)) {
    return false;
  }
  if (req_id > 0 && store.last_applied_req_id > 0 && req_id < store.last_applied_req_id) {
    return false;
  }
  if (push_seq > 0 && store.last_applied_push_seq > 0 && push_seq < store.last_applied_push_seq) {
    return false;
  }
  if (chunk_index < 0 || chunk_count <= 0 || chunk_index >= chunk_count ||
      chunk_count > kLimitCalendarWindowMaxChunks) {
    return false;
  }
  if (chunk_index == 0) {
    if (store.staging_expected_chunks > 0 && push_seq > 0 && store.staging_push_seq > 0 &&
        push_seq < store.staging_push_seq) {
      return false;
    }
    store.staging_req_id = req_id;
    store.staging_push_seq = push_seq;
    store.staging_expected_chunks = chunk_count;
    store.staging_next_chunk = 0;
    store.staging_start_ymd = parse_ymd_iso(window_start);
    store.staging_end_ymd = parse_ymd_iso(window_end);
    store.staging_count = 0;
  } else {
    if (req_id != store.staging_req_id || push_seq != store.staging_push_seq) {
      return false;
    }
    if (chunk_index != store.staging_next_chunk || chunk_count != store.staging_expected_chunks) {
      store.clear_staging();
      return false;
    }
  }

  if (!events.empty()) {
    JsonCursor cur(events);
    JsonArrayIter arr{};
    if (cur.enter_array(arr)) {
      std::string_view raw_ev;
      uint32_t dropped = 0U;
      while (cur.next_elem(arr)) {
        if (store.staging_count >= kMaxCalendarWindowEvents) {
          ++dropped;
          if (!cur.skip_value()) break;
          continue;
        }
        if (!cur.read_raw_value(raw_ev)) break;
        if (parse_calendar_window_event_record(raw_ev, store.staging_events[store.staging_count])) {
          store.staging_count++;
        }
      }
      if (dropped > 0U) {
        note_proto_truncated_records("calendar_window", dropped);
      }
    }
  }

  store.staging_next_chunk++;
  if (store.staging_next_chunk < store.staging_expected_chunks) {
    return false;
  }

  if (req_id > store.last_applied_req_id) {
    store.last_applied_req_id = req_id;
  }
  if (push_seq > store.last_applied_push_seq) {
    store.last_applied_push_seq = push_seq;
  }
  store.count = store.staging_count;
  for (int i = 0; i < store.count; ++i) {
    store.events[i] = store.staging_events[i];
  }
  if (store.staging_start_ymd > 0) store.window_start_ymd = store.staging_start_ymd;
  if (store.staging_end_ymd > 0) store.window_end_ymd = store.staging_end_ymd;
  store.loading = false;
  store.loading_started_ms = 0U;
  store.clear_staging();
  if (rs.cal.selected_event_idx >= store.count) {
    rs.cal.selected_event_idx = -1;
    if (rs.cal.drilldown == CalDrilldown::DETAIL) {
      rs.cal.drilldown = CalDrilldown::NONE;
      rs.cal.delete_confirm_open = false;
    }
  }
  store.rev++;
  return true;
}

namespace {

// Parse JSON browse/area slots directly into out_slots without stack-allocating a full page array.
bool parse_proto_slots_payload_into(std::string_view slots_blob, BrowseSlotItem *out_slots,
                                    size_t max_slots, size_t *out_valid_cnt = nullptr) {
  if (out_slots == nullptr || max_slots == 0U) {
    if (out_valid_cnt != nullptr) *out_valid_cnt = 0U;
    return false;
  }
  bool changed = false;
  size_t valid_cnt = 0U;
  if (!slots_blob.empty()) {
    JsonCursor cur(slots_blob);
    JsonArrayIter arr{};
    if (cur.enter_array(arr)) {
      std::string key_scratch;
      std::string name, id, type, queue_item_id, icon, subtitle;
      std::string col_str;
      uint32_t dropped = 0U;
      while (cur.next_elem(arr)) {
        if (valid_cnt >= max_slots) {
          ++dropped;
          if (!cur.skip_value()) break;
          continue;
        }
        if (cur.peek_type() != JsonType::Object) {
          if (!cur.skip_value()) break;
          continue;
        }
        JsonObjectIter obj{};
        if (!cur.enter_object(obj)) break;
        name.clear();
        id.clear();
        type.clear();
        queue_item_id.clear();
        icon.clear();
        subtitle.clear();
        col_str.clear();
        bool active = false;
        int level = -1;
        bool is_current = false;
        bool has_kelvin_field = false;
        int parsed_kelvin = 0;
        int caps_i = 0, mk_i = 0, xk_i = 0;
        std::string_view key;
        bool ok = true;
        while (cur.next_key(obj, key, key_scratch)) {
          if (key == "n") {
            ok = cur.read_string_or_null(name);
          } else if (key == "id") {
            ok = cur.read_string_or_null(id);
          } else if (key == "t") {
            ok = cur.read_string_or_null(type);
          } else if (key == "a") {
            ok = cur.read_bool_or(active, false);
          } else if (key == "lv") {
            ok = cur.read_int_or(level, -1);
          } else if (key == "qid") {
            ok = cur.read_string_or_null(queue_item_id);
          } else if (key == "cur") {
            ok = cur.read_bool_or(is_current, false);
          } else if (key == "col") {
            ok = cur.read_string_or_null(col_str);
          } else if (key == "k") {
            if (cur.peek_type() == JsonType::Null) {
              ok = cur.read_null();
            } else {
              ok = cur.read_int_or(parsed_kelvin, 0);
              if (ok) has_kelvin_field = true;
            }
          } else if (key == "caps") {
            ok = cur.read_int_or(caps_i, 0);
          } else if (key == "mk") {
            ok = cur.read_int_or(mk_i, 0);
          } else if (key == "xk") {
            ok = cur.read_int_or(xk_i, 0);
          } else if (key == "i") {
            ok = cur.read_string_or_null(icon);
          } else if (key == "sub") {
            ok = cur.read_string_or_null(subtitle);
          } else {
            ok = cur.skip_value();
          }
          if (!ok) break;
        }
        if (!ok || !cur.ok()) break;
        if (name.empty() && id.empty()) continue;

        const uint32_t parsed_rgb = parse_hex_rgb_u24(col_str, 0xFFFFFFFFU);
        const bool has_color = (parsed_rgb != 0xFFFFFFFFU);
        const uint32_t color_rgb = has_color ? parsed_rgb : 0U;
        const bool has_kelvin = has_kelvin_field && ((type == "climate") || parsed_kelvin > 0);
        const int kelvin = has_kelvin ? parsed_kelvin : 0;
        const uint16_t caps = static_cast<uint16_t>(std::clamp(caps_i, 0, 65535));
        const uint16_t min_kelvin = static_cast<uint16_t>(std::clamp(mk_i, 0, 65535));
        const uint16_t max_kelvin = static_cast<uint16_t>(std::clamp(xk_i, 0, 65535));

        BrowseSlotItem &dst = out_slots[valid_cnt];
        if (dst.active != active) { dst.active = active; changed = true; }
        if (dst.level != level) { dst.level = level; changed = true; }
        if (dst.is_current != is_current) { dst.is_current = is_current; changed = true; }
        if (dst.has_color != has_color) { dst.has_color = has_color; changed = true; }
        if (dst.color_rgb != color_rgb) { dst.color_rgb = color_rgb; changed = true; }
        if (dst.kelvin != kelvin) { dst.kelvin = kelvin; changed = true; }
        if (dst.has_kelvin != has_kelvin) { dst.has_kelvin = has_kelvin; changed = true; }
        if (dst.caps != caps) { dst.caps = caps; changed = true; }
        if (dst.min_kelvin != min_kelvin) { dst.min_kelvin = min_kelvin; changed = true; }
        if (dst.max_kelvin != max_kelvin) { dst.max_kelvin = max_kelvin; changed = true; }
        if (dst.name != name) { dst.name = name; changed = true; }
        if (dst.id != id) { dst.id = id; changed = true; }
        if (dst.type != type) { dst.type = type; changed = true; }
        if (dst.queue_item_id != queue_item_id) { dst.queue_item_id = queue_item_id; changed = true; }
        if (dst.icon != icon) { dst.icon = icon; changed = true; }
        if (dst.subtitle != subtitle) { dst.subtitle = subtitle; changed = true; }
        ++valid_cnt;
      }
      if (dropped > 0U) {
        note_proto_truncated_records("slots", dropped);
      }
    }
  }
  for (size_t i = valid_cnt; i < max_slots; ++i) {
    BrowseSlotItem &dst = out_slots[i];
    if (dst.active || dst.level != -1 || dst.is_current || dst.has_color || dst.color_rgb != 0U ||
        dst.kelvin != 0 || dst.has_kelvin || dst.caps != 0U || dst.min_kelvin != 0U || dst.max_kelvin != 0U ||
        !dst.name.empty() || !dst.id.empty() || !dst.type.empty() ||
        !dst.queue_item_id.empty() || !dst.icon.empty() || !dst.subtitle.empty()) {
      dst = BrowseSlotItem{};
      changed = true;
    }
  }
  if (out_valid_cnt != nullptr) *out_valid_cnt = valid_cnt;
  return changed;
}

}  // namespace

// Parse Protocol v1 JSON browse/area slots array ([{n,id,t,a,lv,...}, ...])
size_t parse_proto_slots_payload(std::string_view slots_blob, BrowseSlotItem *out_slots, size_t max_slots) {
  size_t valid_cnt = 0U;
  parse_proto_slots_payload_into(slots_blob, out_slots, max_slots, &valid_cnt);
  return valid_cnt;
}

void append_music_lyrics_records_blob(std::string_view blob,
                                      PsramVector<MusicLyricLine> &dst,
                                      size_t max_total) {
  const std::string_view trimmed = trim_ascii_ws(blob);
  if (trimmed.empty() || dst.size() >= max_total) return;

  // Canonical Protocol v1 JSON lyrics format: [[t_ms, "text"], ...]
  JsonCursor cur(trimmed);
  JsonArrayIter outer{};
  if (!cur.enter_array(outer)) return;
  uint32_t dropped = 0U;
  while (cur.next_elem(outer)) {
    if (dst.size() >= max_total) {
      ++dropped;
      if (!cur.skip_value()) break;
      continue;
    }
    if (cur.peek_type() != JsonType::Array) {
      if (!cur.skip_value()) break;
      continue;
    }
    JsonArrayIter pair{};
    if (!cur.enter_array(pair)) break;
    int t_ms = -1;
    PsramString text;
    if (!cur.next_elem(pair) || !cur.read_int_or(t_ms, -1)) break;
    if (!cur.next_elem(pair) || !cur.read_string_or_null(text)) break;
    while (cur.next_elem(pair)) {
      if (!cur.skip_value()) return;
    }
    if (!cur.ok()) break;
    MusicLyricLine line{};
    line.t_ms = static_cast<int32_t>(t_ms);
    line.text = std::move(text);
    dst.push_back(std::move(line));
  }
  if (dropped > 0U) {
    note_proto_truncated_records("music_lyrics", dropped);
  }
}

bool apply_music_lyrics_action(int req_id,
                               int push_seq,
                               int chunk_index,
                               int chunk_count,
                               std::string_view track_key,
                               bool synced,
                               std::string_view lines_blob,
                               MusicLyricsState &st) {
  if (req_id > 0 && st.latest_req_id > 0 && req_id < st.latest_req_id) {
    return false;
  }
  if (push_seq > 0 && st.last_applied_push_seq > 0 && push_seq < st.last_applied_push_seq) {
    return false;
  }
  if (chunk_count <= 0 || chunk_index < 0 || chunk_index >= chunk_count ||
      chunk_count > kLimitLyricsMaxChunks) {
    return false;
  }
  const int eff_chunk_count = chunk_count;
  const int eff_chunk_index = chunk_index;

  if (eff_chunk_index == 0) {
    if (st.staging_expected_chunks > 0 && push_seq > 0 && st.staging_push_seq > 0 &&
        push_seq < st.staging_push_seq) {
      return false;
    }
    st.staging_req_id = req_id;
    st.staging_push_seq = push_seq;
    st.staging_expected_chunks = eff_chunk_count;
    st.staging_next_chunk = 0;
    st.staging_track_key = std::string(track_key);
    st.staging_synced = synced;
    st.staging_lines.clear();
    st.staging_lines.reserve(std::min<size_t>(kMaxMusicLyricLines, 64U));
  } else {
    if (req_id != st.staging_req_id || push_seq != st.staging_push_seq) {
      return false;
    }
    if (eff_chunk_index != st.staging_next_chunk || eff_chunk_count != st.staging_expected_chunks) {
      st.clear_staging();
      return false;
    }
  }

  append_music_lyrics_records_blob(lines_blob, st.staging_lines, kMaxMusicLyricLines);
  st.staging_next_chunk = eff_chunk_index + 1;
  if (st.staging_next_chunk < st.staging_expected_chunks) {
    return false;
  }

  if (push_seq > st.last_applied_push_seq) {
    st.last_applied_push_seq = push_seq;
  }
  st.track_key = std::move(st.staging_track_key);
  st.synced = st.staging_synced;
  st.lines = std::move(st.staging_lines);
  if (st.synced && st.lines.size() > 1U) {
    std::stable_sort(st.lines.begin(), st.lines.end(),
                     [](const MusicLyricLine &a, const MusicLyricLine &b) {
                       return a.t_ms < b.t_ms;
                     });
  }
  st.loading = false;
  st.active_line_idx = -1;
  st.scroll_px = 0;
  st.target_scroll_px = 0;
  st.from_scroll_px = 0;
  st.scroll_anim_start_ms = 0;
  st.manual_override_until_ms = 0;
  st.clear_staging();
  st.rev++;
  return true;
}

// Shared slot-response applier for both set_browse_slots and set_area_slots.
bool apply_slots_action(int req_id,
                        int push_seq,
                        std::string_view area_id,
                        std::string_view mode,
                        int page,
                        int total_pages,
                        std::string_view slots_blob,
                        uint32_t now_ms,
                        bool force_area_entities,
                        DeviceRuntimeState &rt,
                        bool *out_changed) {
  const latter_rpc::SlotChannel ch =
      force_area_entities ? latter_rpc::SlotChannel::AREA_ENTITIES
                          : latter_rpc::classify_browse_mode(mode);
  const size_t ch_idx = static_cast<size_t>(ch);
  if (!latter_rpc::accept_req_id(ch, req_id)) {
    if (out_changed != nullptr) *out_changed = false;
    return false;
  }
  if (push_seq > 0 && rt.slot_last_push_seq[ch_idx] > 0 && push_seq < rt.slot_last_push_seq[ch_idx]) {
    if (out_changed != nullptr) *out_changed = false;
    return false;
  }
  if (ch == latter_rpc::SlotChannel::AREA_ENTITIES && req_id == 0 && mode != "area_entity" &&
      !area_id.empty() && !rt.area.active_area_id.empty() && area_id != rt.area.active_area_id) {
    if (out_changed != nullptr) *out_changed = false;
    return false;
  }

  static_assert(DeviceRuntimeState::kListSlotsPerPage >= DeviceRuntimeState::kCardSlotsPerPage);
  const size_t max_items =
      (ch == latter_rpc::SlotChannel::AREA_ENTITIES) ? DeviceRuntimeState::kCardSlotsPerPage
                                                     : DeviceRuntimeState::kListSlotsPerPage;

  int new_page = rt.slot_page_for(ch);
  if (ch == latter_rpc::SlotChannel::MUSIC) {
    if (now_ms == 0 || static_cast<uint32_t>(now_ms - rt.last_music_page_req_ms) > 350U ||
        page == rt.slot_page_for(ch)) {
      new_page = page;
    }
  } else {
    new_page = page;
  }
  const std::string new_browse_mode =
      (ch == latter_rpc::SlotChannel::AREA_ENTITIES) ? std::string("entities") : rt.area.browse_mode;

  BrowseSlotItem *cur = rt.slots_for(ch);
  bool changed = (new_page != rt.slot_page_for(ch)) ||
                 (total_pages != rt.slot_total_pages_for(ch)) ||
                 ((ch == latter_rpc::SlotChannel::AREA_ENTITIES) && (new_browse_mode != rt.area.browse_mode));
  if (parse_proto_slots_payload_into(slots_blob, cur, max_items)) {
    changed = true;
  }
  if (push_seq > rt.slot_last_push_seq[ch_idx]) {
    rt.slot_last_push_seq[ch_idx] = push_seq;
  }
  rt.slot_page_for(ch) = new_page;
  rt.slot_total_pages_for(ch) = total_pages;
  if (changed) {
    ++rt.slot_rev_for(ch);
  }
  if (ch == latter_rpc::SlotChannel::AREA_ENTITIES) {
    rt.area.browse_mode = new_browse_mode;
    if (rt.nav.gui_page == PageId::AREA &&
        rt.nav.area_subpage == 2 /* AreaSubpage::LIGHT_DETAIL */ &&
        !rt.area.light_insp_entity_id.empty()) {
      const bool is_light_like =
          (rt.area.light_insp_domain == "light" ||
           rt.area.light_insp_domain == "switch" ||
           rt.area.light_insp_domain == "input_boolean" ||
           rt.area.light_insp_domain == "cover" ||
           rt.area.light_insp_domain == "fan");
      const bool is_climate = (rt.area.light_insp_domain == "climate");
      if (is_light_like || is_climate) {
        const bool local_edit_guard =
            (rt.area.light_insp_local_edit_ms != 0U) && (now_ms != 0U) &&
            static_cast<int32_t>(now_ms - rt.area.light_insp_local_edit_ms) >= 0 &&
            static_cast<uint32_t>(now_ms - rt.area.light_insp_local_edit_ms) < 1500U;
        for (size_t i = 0; i < max_items; ++i) {
          if (cur[i].id != rt.area.light_insp_entity_id) continue;
          const bool was_unlinked = (rt.area.light_insp_slot < 0);
          rt.area.light_insp_slot = static_cast<int>(i);
          if (is_climate && cur[i].type == "climate") {
            auto &hub = home_hub_state();
            const bool hub_edit_guard =
                !hub.local_edit_entity.empty() && hub.local_edit_entity == cur[i].id &&
                hub.local_edit_ms != 0U && now_ms != 0U &&
                static_cast<int32_t>(now_ms - hub.local_edit_ms) >= 0 &&
                static_cast<uint32_t>(now_ms - hub.local_edit_ms) < 1500U;
            if (!local_edit_guard && !hub_edit_guard) {
              if (rt.area.light_insp_active != cur[i].active) {
                rt.area.light_insp_active = cur[i].active;
                changed = true;
              }
              if (rt.area.light_insp_caps != cur[i].caps) {
                rt.area.light_insp_caps = cur[i].caps;
                changed = true;
              }
              if (cur[i].level > 0 && rt.area.light_insp_bri_pct != cur[i].level) {
                rt.area.light_insp_bri_pct = cur[i].level;
                changed = true;
              }
              // Upsert ThermostatZoneItem in home_hub_state().area_climates so
              // render_area_climate_detail() hydrates mode, caps, target_temp, and current_temp.
              ThermostatZoneItem *zone = nullptr;
              for (auto &ac_item : hub.area_climates) {
                if (ac_item.entity_id == cur[i].id) {
                  zone = &ac_item;
                  break;
                }
              }
              if (zone == nullptr) {
                if (hub.area_climate_count() < kMaxAreaClimates) {
                  hub.area_climates.emplace_back();
                  zone = &hub.area_climates.back();
                } else {
                  zone = &hub.area_climates.back();
                  *zone = ThermostatZoneItem{};
                }
                zone->entity_id = cur[i].id;
                changed = true;
              }
              const std::string next_name =
                  !cur[i].name.empty() ? cur[i].name : rt.area.light_insp_name;
              if (!next_name.empty() && zone->name != next_name) {
                zone->name = next_name;
                changed = true;
              }
              const uint16_t next_caps = (cur[i].caps != 0U) ? cur[i].caps : kClimateCapDefault;
              if (zone->caps != next_caps) {
                zone->caps = next_caps;
                changed = true;
              }
              if (cur[i].level > 0 && zone->target_temp != cur[i].level) {
                zone->target_temp = cur[i].level;
                changed = true;
              }
              const std::string_view raw_mode = trim_ascii_ws(cur[i].subtitle);
              if (!raw_mode.empty()) {
                if (zone->mode != raw_mode) {
                  zone->mode.assign(raw_mode);
                  changed = true;
                }
              } else if (zone->mode.empty()) {
                zone->mode = cur[i].active ? "heat" : "off";
                changed = true;
              }
              if (cur[i].has_kelvin) {
                const float parsed_cur = static_cast<float>(cur[i].kelvin);
                if (std::isnan(zone->current_temp) || std::fabs(zone->current_temp - parsed_cur) > 0.05f) {
                  zone->current_temp = parsed_cur;
                  changed = true;
                }
              }
            }
          } else if (is_light_like) {
            const bool init_open = (mode == "area_entity" && was_unlinked);
            if (!local_edit_guard && sync_light_inspector_from_slot(cur[i], rt.area, init_open)) {
              changed = true;
            }
          }
          break;
        }
      }
    }
  }
  if (out_changed != nullptr) *out_changed = changed;
  return true;
}

void sync_multi_timer_globals(bool &out_any_running, bool &out_any_paused,
                              int &out_min_rem_sec, int &out_active_dur_sec,
                              uint32_t &out_min_target_ms, int view_slot) {
  auto &ts = runtime_state().timers;
  auto *slots = ts.slots;
  const int cnt = std::clamp<int>(ts.active_count, 1, kMaxTimers);
  const int eff_view = (view_slot >= 0) ? view_slot : ts.view_slot;
  bool any_run = false;
  bool any_pau = false;
  int min_rem = 0;
  int act_dur = slots[0].duration_sec;
  uint32_t min_t = 0;

  for (int i = 0; i < cnt; i++) {
    if (slots[i].running) {
      if (!any_run || slots[i].remaining_sec < min_rem) {
        min_rem = slots[i].remaining_sec;
        act_dur = slots[i].duration_sec;
        min_t   = slots[i].target_ms;
      }
      any_run = true;
    } else if (slots[i].paused && !any_run) {
      if (!any_pau || slots[i].remaining_sec < min_rem) {
        min_rem = slots[i].remaining_sec;
        act_dur = slots[i].duration_sec;
      }
      any_pau = true;
    }
  }
  if (!any_run && !any_pau) {
    int v_idx = (eff_view >= 1 && eff_view <= cnt) ? (eff_view - 1) : 0;
    min_rem = slots[v_idx].duration_sec;
    act_dur = slots[v_idx].duration_sec;
  }
  out_any_running    = any_run;
  out_any_paused     = any_pau;
  out_min_rem_sec    = min_rem;
  out_active_dur_sec = act_dur;
  out_min_target_ms  = min_t;
}

int upsert_voice_timer_slot(const std::string &id_str, const std::string &name_str,
                            int total_sec, int left_sec, bool is_act, uint32_t now_ms) {
  auto &ts = runtime_state().timers;
  auto *slots = ts.slots;
  int cnt = std::clamp<int>(ts.active_count, 1, kMaxTimers);
  ts.active_count = static_cast<uint8_t>(cnt);
  if (total_sec <= 0) total_sec = std::max(60, left_sec);

  for (int i = 0; i < cnt; ++i) {
    if (slots[i].pending_ha_adopt &&
        static_cast<uint32_t>(now_ms - slots[i].pending_adopt_ms) > 5000U) {
      slots[i].pending_ha_adopt = false;
      slots[i].pending_adopt_ms = 0U;
    }
  }

  int target = -1;

  // 1. Exact timer_id match
  if (!id_str.empty()) {
    for (int i = 0; i < cnt; ++i) {
      if (slots[i].id == id_str) {
        target = i;
        break;
      }
    }
  }

  // 2. Adopt HA timer_id echoed back for a locally started touchscreen timer
  if (target < 0 && !id_str.empty()) {
    for (int i = 0; i < cnt; ++i) {
      if (slots[i].id.empty() && slots[i].pending_ha_adopt &&
          slots[i].duration_sec == total_sec &&
          (name_str.empty() || slots[i].name.empty() || eq_ascii_ci_sv(slots[i].name, name_str))) {
        target = i;
        break;
      }
    }
  }

  // 3. Idle preset name match (never overwrite a running/paused slot with a distinct timer_id)
  if (target < 0 && !name_str.empty()) {
    for (int i = 0; i < cnt; ++i) {
      if (!slots[i].name.empty() && slots[i].id.empty() &&
          (id_str.empty() || (!slots[i].running && !slots[i].paused)) &&
          eq_ascii_ci_sv(slots[i].name, name_str)) {
        target = i;
        break;
      }
    }
  }

  // 4. First idle slot or append up to kMaxTimers
  if (target < 0) {
    for (int i = 0; i < cnt; ++i) {
      if (!slots[i].running && !slots[i].paused) {
        target = i;
        break;
      }
    }
    if (target < 0) {
      if (cnt < kMaxTimers) {
        target = cnt;
        ts.active_count = static_cast<uint8_t>(cnt + 1);
      } else {
        target = kMaxTimers - 1;
      }
    } else if (target == 0 && cnt < kMaxTimers) {
      bool all_idle = true;
      for (int i = 0; i < cnt; ++i) {
        if (slots[i].running || slots[i].paused) {
          all_idle = false;
          break;
        }
      }
      if (all_idle) {
        for (int i = cnt; i > 0; --i) {
          slots[i] = slots[i - 1];
        }
        slots[0].pending_ha_adopt = false;
        slots[0].pending_adopt_ms = 0U;
        slots[0].last_local_edit_ms = 0U;
        ts.active_count = static_cast<uint8_t>(cnt + 1);
      }
    }
  }

  const bool same_id = (!id_str.empty() && slots[target].id == id_str);
  const bool was_pending_adopt = (!same_id && !id_str.empty() && slots[target].pending_ha_adopt);
  slots[target].id = id_str;
  slots[target].pending_ha_adopt = false;
  slots[target].pending_adopt_ms = 0U;
  if (!name_str.empty() || (!same_id && !was_pending_adopt)) {
    slots[target].name = name_str;
  }

  const bool recent_local_edit =
      (slots[target].last_local_edit_ms != 0U) &&
      (static_cast<uint32_t>(now_ms - slots[target].last_local_edit_ms) < 1200U);
  if ((was_pending_adopt || (same_id && recent_local_edit)) &&
      (slots[target].running == is_act) && (slots[target].paused == !is_act)) {
    slots[target].duration_sec = std::max(slots[target].duration_sec, total_sec);
    return target;
  }

  slots[target].duration_sec  = total_sec;
  slots[target].remaining_sec = left_sec;
  slots[target].target_ms     = now_ms + static_cast<uint32_t>(left_sec) * 1000U;
  slots[target].running       = is_act;
  slots[target].paused        = !is_act;
  return target;
}

int collect_configured_remote_slots(std::vector<int> &out_slots) {
  out_slots.clear();
  const auto &slots = remote_slots();
  for (size_t i = 0; i < slots.size(); ++i) {
    if (is_configured_remote_slot(slots[i].entity_id)) {
      out_slots.push_back(static_cast<int>(i));
    }
  }
  return static_cast<int>(out_slots.size());
}

int collect_other_remote_slots(int active_slot, std::vector<int> &out_slots) {
  out_slots.clear();
  const auto &slots = remote_slots();
  for (size_t i = 0; i < slots.size(); ++i) {
    const int idx = static_cast<int>(i);
    if (idx != active_slot && is_configured_remote_slot(slots[i].entity_id)) {
      out_slots.push_back(idx);
    }
  }
  return static_cast<int>(out_slots.size());
}

int resolve_active_remote_slot(int active_slot) {
  const auto &slots = remote_slots();
  if (active_slot >= 0 && static_cast<size_t>(active_slot) < slots.size() &&
      is_configured_remote_slot(slots[static_cast<size_t>(active_slot)].entity_id)) {
    return active_slot;
  }
  for (size_t i = 0; i < slots.size(); ++i) {
    if (is_configured_remote_slot(slots[i].entity_id)) return static_cast<int>(i);
  }
  return 0;
}

std::string resolve_active_carousel_camera_id(const CameraRecord *cams,
                                              size_t cam_cnt,
                                              std::string_view fallback_cam_url) {
  auto &rs = runtime_state();
  if (rs.alert.active && !rs.alert.camera_entity.empty()) {
    return rs.alert.camera_entity;
  }
  const int cnt = static_cast<int>(cam_cnt);
  if (cams != nullptr && cnt > 0) {
    int idx = rs.cameras.selected_idx;
    if (rs.nav.gui_page == PageId::CAMERAS && rs.cameras.tab == CamerasTab::PINNED) {
      const int pidx = find_pinned_camera_index(cams, cnt);
      if (pidx >= 0) idx = pidx;
    } else if (rs.nav.gui_page == PageId::CAMERAS && rs.cameras.tab == CamerasTab::CAROUSEL) {
      std::vector<int> car;
      const int cc = collect_carousel_camera_indices(cams, cnt, car);
      if (cc > 0) idx = car[static_cast<size_t>(std::clamp(rs.cameras.carousel_idx, 0, cc - 1))];
    }
    if (idx < 0 || idx >= cnt) {
      rs.cameras.selected_idx = 0;
      idx = 0;
    }
    return cams[idx].entity_id.str();
  }
  const size_t epos = fallback_cam_url.find("entity_id=");
  if (epos != std::string_view::npos) {
    const size_t start = epos + 10U;
    const size_t amp = fallback_cam_url.find('&', start);
    return std::string((amp == std::string_view::npos)
                           ? fallback_cam_url.substr(start)
                           : fallback_cam_url.substr(start, amp - start));
  }
  return "";
}

std::string build_carousel_camera_url(std::string_view base_cam_url,
                                      const CameraRecord *cams,
                                      size_t cam_cnt,
                                      uint32_t now_ms) {
  if (base_cam_url.empty()) return "";
  const auto &rs = runtime_state();
  const std::string ent = resolve_active_carousel_camera_id(cams, cam_cnt, base_cam_url);
  const bool eff_rot90 = (rs.cameras.tab == CamerasTab::CAROUSEL) ? false : cam_landscape_mode();
  return build_camera_snapshot_url(
      base_cam_url, ent, rs.cameras.effective_fill(persisted_prefs()), eff_rot90, now_ms);
}

bool dispatch_proto_domain_push(std::string_view domain, std::string_view payload, uint32_t now_ms) {
  if (domain == "area_telemetry") {
    if (payload.size() > kDomainMaxPayloadBytesAreaTelemetry) return false;
    return parse_proto_area_telemetry_payload(payload, area_ctx_state(), home_hub_state(), now_ms);
  }
  if (domain == "device_media_urls") {
    if (payload.size() > kDomainMaxPayloadBytesDeviceMediaUrls) return false;
    return parse_proto_device_media_urls_payload(payload, area_ctx_state());
  }
  if (domain == "device_runtime_config") {
    if (payload.size() > kDomainMaxPayloadBytesDeviceRuntimeConfig) return false;
    return parse_proto_device_runtime_config_payload(payload, area_ctx_state(), home_hub_state());
  }
  if (domain == "home_hub_catalog") {
    if (payload.size() > kDomainMaxPayloadBytesHomeHubCatalog) return false;
    return parse_proto_home_hub_catalog_payload(payload, home_hub_state(), area_ctx_state());
  }
  if (domain == "home_hub_live") {
    if (payload.size() > kDomainMaxPayloadBytesHomeHubLive) return false;
    return parse_proto_home_hub_live_payload(payload, home_hub_state(), now_ms);
  }
  if (domain == "cameras_catalog") {
    if (payload.size() > kDomainMaxPayloadBytesCamerasCatalog) return false;
    return parse_proto_cameras_catalog_payload(payload, cameras_state());
  }
  if (domain == "intercom_call") {
    if (payload.size() > kDomainMaxPayloadBytesIntercomCall) return false;
    return parse_proto_intercom_call_payload(payload, now_ms, intercom_call_state());
  }
  if (domain == "intercom_peers") {
    if (payload.size() > kDomainMaxPayloadBytesIntercomPeers) return false;
    return parse_proto_intercom_peers_payload(payload, intercom_peers_state());
  }
  if (domain == "active_media") {
    if (payload.size() > kDomainMaxPayloadBytesActiveMedia) return false;
    return parse_proto_media_payload(payload, media_state(), now_ms);
  }
  if (domain == "remote_catalog") {
    if (payload.size() > kDomainMaxPayloadBytesRemoteCatalog) return false;
    return parse_proto_remote_catalog_payload(payload, remote_state());
  }
  if (domain == "remote_live") {
    if (payload.size() > kDomainMaxPayloadBytesRemoteLive) return false;
    return parse_proto_remote_live_payload(payload, remote_state());
  }
  if (domain == "weather_forecast") {
    if (payload.size() > kDomainMaxPayloadBytesWeatherForecast) return false;
    return parse_proto_weather_payload(payload, weather_state());
  }
  if (domain == "calendar_agenda") {
    if (payload.size() > kDomainMaxPayloadBytesCalendarAgenda) return false;
    return parse_proto_calendar_payload(payload, calendar_state());
  }
  if (domain == "device_prefs") {
    if (payload.size() > kDomainMaxPayloadBytesDevicePrefs) return false;
    uint32_t eff_mask = 0U;
    const bool parsed = parse_proto_device_prefs_payload(payload, eff_mask, now_ms);
    device_prefs_state().last_effects = eff_mask;
    return parsed;
  }
  if (domain == "device_prefs_patch") {
    if (payload.size() > kDomainMaxPayloadBytesDevicePrefsPatch) return false;
    uint32_t eff_mask = 0U;
    const bool parsed = parse_proto_device_prefs_patch_payload(payload, eff_mask, now_ms);
    device_prefs_state().last_effects = eff_mask;
    return parsed;
  }
  if (domain == "shortcuts") {
    if (payload.size() > kDomainMaxPayloadBytesShortcuts) return false;
    return parse_proto_shortcuts_payload(payload, shortcuts_state());
  }
  if (domain == "icon_pack") {
    if (payload.size() > kDomainMaxPayloadBytesIconPack) return false;
    return parse_proto_icon_pack_payload(payload);
  }
  return false;
}

}  // namespace latter_core
