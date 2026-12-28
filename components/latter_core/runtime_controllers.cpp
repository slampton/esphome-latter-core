#if __has_include("audio_router.h")
#include "audio_router.h"
#include "hal_battery.h"
#include "hal_display_lifecycle.h"
#include "hal_link_report.h"
#include "hal_radio_policy.h"
#include "hal_sleep_pm.h"
#include "hal_video_stream.h"
#include "latter_prof.h"
#include "state/state_nvs_snapshot.h"
#include "latter_rpc.h"
#include "latter_actions.h"
#else
#include "../../include/audio_router.h"
#include "../../include/hal_battery.h"
#include "../../include/hal_display_lifecycle.h"
#include "../../include/hal_link_report.h"
#include "../../include/hal_radio_policy.h"
#include "../../include/hal_sleep_pm.h"
#include "../../include/hal_video_stream.h"
#include "../../include/latter_prof.h"
#include "../../include/state/state_nvs_snapshot.h"
#include "../../include/latter_rpc.h"
#include "../../include/latter_actions.h"
#endif

#include <algorithm>
#include <cctype>
#include <cmath>
#include <memory>
#include <string>
#include <string_view>

namespace latter_core {

namespace {
template <typename T>
LATTER_NOINLINE void reinit_in_place(T &obj) {
  std::destroy_at(&obj);
  std::construct_at(&obj);
}
}  // namespace

// ==============================================================================
// 1. ProtoDomainReducer — Deterministic Protocol v1 Inbound Domain State Reducer
// ==============================================================================

void ProtoDomainReducer::reset() {
  reinit_in_place(*this);
}

void ProtoDomainReducer::sync_remote_availability(bool has_remote) noexcept {
  remote_cfg_primed_ = true;
  prev_has_remote_ = has_remote;
}

void reconcile_deferred_remote_config_on_exit(uint32_t now_ms) {
  const auto &rem = remote_state();
  if (rem.epoch == 0U || !rem.slots_summary.empty() || !has_any_configured_remote()) {
    return;
  }
  parse_latter_remote_slots_summary(rem.slots_summary);
  const bool now_has_remote = has_any_configured_remote();
  proto_domain_reducer().sync_remote_availability(now_has_remote);
  ShortcutItem *dock_buf = dock_items_scratch();
  const int dock_cnt = collect_effective_dock_items(dock_buf, kMaxEffectiveDockItems);
  const int max_dock_pages = std::max(1, (dock_cnt + 3) / 4);
  if (home_dock_page() < 0 || home_dock_page() >= max_dock_pages) {
    home_dock_page() = std::max(0, max_dock_pages - 1);
  }
  schedule_hibernate_snapshot_save(now_ms);
}

MusicAutoOpenResult try_auto_open_music_on_playback_start(
    DeviceRuntimeState &rs,
    const MediaState &ms,
    const PersistedDevicePrefs &prefs,
    uint32_t now_ms,
    bool pin_pad_open,
    int local_album_art_w,
    bool is_local_play_event,
    uint32_t last_touch_ms) {
  MusicAutoOpenResult res{};
  const MusicAutoOpenMode mode = prefs.music_auto_open_enum();
  if (mode == MusicAutoOpenMode::Off) {
    return res;
  }

  if (is_local_play_event) {
    const bool local_is_default =
        ms.active_speaker.empty() || (ms.is_local && ms.is_default_speaker);
    if (!local_is_default) {
      return res;
    }
  } else if (!ms.is_default_speaker) {
    return res;
  }

  const bool alert_ring =
      rs.alarms.ringing || rs.timers.ringing || rs.alarms.find_my_active || rs.alert.active;
  const bool ota_or_hib = rs.nav.ota_in_progress || rs.nav.is_hibernating;
  const bool va_busy = rs.voice.active || rs.voice.tts_received;
  const bool overlay_busy =
      pin_pad_open || rs.nav.shortcut_confirm.open || rs.nav.quick_actions_open;
  const bool game_busy = (rs.nav.gui_page == PageId::GAMES && rs.nav.active_game > 0);
  const bool cam_busy =
      rs.intercom.cam_call_active || rs.intercom.cam_listen_active ||
      rs.intercom.cam_intercom_ptt_active;
  const bool cal_busy =
      (rs.nav.gui_page == PageId::CALENDAR &&
       (rs.cal.drilldown >= CalDrilldown::ADD_STEP1 || rs.cal.dictation_field != 0U ||
        rs.cal.delete_confirm_open));
  const bool showcase_busy = rs.showcase.is_active(now_ms);

  if (alert_ring || ota_or_hib || va_busy || overlay_busy || game_busy || cam_busy ||
      cal_busy || showcase_busy) {
    return res;
  }

  const int start_page = resolve_start_screen_page(prefs);
  if (!audio_session().should_auto_open_music_page(
          rs.nav.gui_page, prefs.home_screen_enabled, start_page, alert_ring, now_ms,
          ota_or_hib)) {
    return res;
  }

  (void)last_touch_ms;
  // Already awake inside Music: preserve the user's current Music view (Now Playing, Lyrics,
  // Library, Track, Speakers) and overlays instead of hijacking views on playback resume (D-127).
  if (rs.nav.gui_page == PageId::MUSIC && rs.nav.display_power_state == 0) {
    return res;
  }

  const bool will_be_awake =
      (rs.nav.display_power_state == 0) ||
      (rs.nav.display_power_state == 1 && !prefs.bedtime_active);

  rs.nav.gui_page = PageId::MUSIC;
  rs.nav.home_subpage = 0;
  rs.nav.active_game = 0;
  rs.music.reset_overlays();
  rs.music.direct_nav = false;

  const std::string cur_key = build_music_track_key(ms.title, ms.artist);
  const bool is_speech = is_speech_media_type(ms.media_type);

  if (mode == MusicAutoOpenMode::Lyrics) {
    rs.music.lyrics_auto_managed = true;
    if (is_speech) {
      rs.music.view = MusicView::NOW_PLAYING;
      rs.music.lyrics_auto_fallback = true;
    } else if (!cur_key.empty() && rs.music.lyrics.track_key == cur_key &&
               !rs.music.lyrics.loading) {
      if (rs.music.lyrics.lines.empty()) {
        rs.music.view = MusicView::NOW_PLAYING;
        rs.music.lyrics_auto_fallback = true;
      } else {
        rs.music.view = MusicView::LYRICS;
        rs.music.lyrics_auto_fallback = false;
      }
    } else {
      rs.music.view = MusicView::LYRICS;
      rs.music.lyrics_auto_fallback = false;
    }
  } else {
    rs.music.view = MusicView::NOW_PLAYING;
    rs.music.clear_lyrics_auto_state();
  }
  rs.music.sync_carousel_for_view();
  res.opened = true;

  if (rs.nav.display_power_state == 1 && !prefs.bedtime_active) {
    res.wake_from_screensaver = true;
  }

  if (will_be_awake) {
    res.mark_dirty_full = true;
    if (!ms.art_url.empty() &&
        std::string_view(pref_album_art_style_cstr(prefs)) != "None" &&
        (!ms.is_local || local_album_art_w == 0) &&
        ms.art_url != rs.music.loaded_art_url) {
      res.fetch_remote_art = true;
    }
    if (rs.music.view == MusicView::LYRICS && !is_speech && !cur_key.empty() &&
        rs.music.lyrics.track_key != cur_key) {
      auto &lyr = rs.music.lyrics;
      lyr.track_key = cur_key;
      lyr.loading = true;
      lyr.lines.clear();
      lyr.active_line_idx = -1;
      lyr.scroll_px = 0;
      lyr.target_scroll_px = 0;
      lyr.scroll_anim_start_ms = 0U;
      lyr.manual_override_until_ms = 0U;
      res.fetch_music_lyrics = true;
    }
  }

  return res;
}

LyricsAutoViewResult reconcile_lyrics_auto_view(
    DeviceRuntimeState &rs,
    const MediaState &ms,
    const PersistedDevicePrefs &prefs) {
  LyricsAutoViewResult res{};
  if (rs.nav.gui_page != PageId::MUSIC || !rs.music.lyrics_auto_managed ||
      prefs.music_auto_open_enum() != MusicAutoOpenMode::Lyrics ||
      rs.music.drilldown != MusicDrilldown::NONE ||
      rs.music.takeover != MusicTakeover::NONE) {
    return res;
  }

  const std::string cur_key = build_music_track_key(ms.title, ms.artist);
  if (cur_key.empty() || rs.music.lyrics.track_key != cur_key || rs.music.lyrics.loading) {
    return res;
  }

  if (rs.music.view == MusicView::LYRICS && rs.music.lyrics.lines.empty()) {
    rs.music.view = MusicView::NOW_PLAYING;
    rs.music.lyrics_auto_fallback = true;
    rs.music.sync_carousel_for_view();
    res.view_changed = true;
    if (!ms.art_url.empty() &&
        std::string_view(pref_album_art_style_cstr(prefs)) != "None" &&
        ms.art_url != rs.music.loaded_art_url) {
      res.fetch_remote_art = true;
    }
  } else if (rs.music.view == MusicView::NOW_PLAYING && rs.music.lyrics_auto_fallback &&
             !rs.music.lyrics.lines.empty() && !is_speech_media_type(ms.media_type)) {
    rs.music.view = MusicView::LYRICS;
    rs.music.lyrics_auto_fallback = false;
    rs.music.sync_carousel_for_view();
    res.view_changed = true;
  }
  return res;
}

void ProtoDomainReducer::reduce_area_context_(const ProtoReduceContext &ctx, ProtoDomainEffects &eff) {
  auto &r = runtime_state();
  auto &prefs = persisted_prefs();
  {
    const auto &st = area_ctx_state();
    const bool first_area_ctx = !area_ctx_primed_;
    area_ctx_primed_ = true;
    const bool area_icon_changed = (st.area_icon != prev_area_icon_);
    prev_area_icon_ = st.area_icon;
    const bool ambient_light_changed = (st.area_ambient_light != prev_area_ambient_light_);
    prev_area_ambient_light_ = st.area_ambient_light;

    r.area.active_area_name = st.area_name;
    latter_area_label() = st.area_name;

    const bool was_unassigned = r.area.active_area_id.empty();
    const bool area_changed = !st.area_id.empty() && st.area_id != r.area.active_area_id;
    const bool area_cleared = !area_changed && st.area_id.empty() && !r.area.active_area_id.empty();
    auto same_opt_float = [](float a, float b) noexcept -> bool {
      if (std::isnan(a) && std::isnan(b)) return true;
      if (std::isnan(a) || std::isnan(b)) return false;
      return std::fabs(a - b) < 0.05f;
    };
    const bool area_name_changed = (st.area_name != prev_area_name_);
    prev_area_name_ = st.area_name;
    const bool area_temp_changed = !same_opt_float(st.area_temp, prev_area_temp_);
    prev_area_temp_ = st.area_temp;
    const bool area_humidity_changed = !same_opt_float(st.area_humidity, prev_area_humidity_);
    prev_area_humidity_ = st.area_humidity;
    const bool climates_changed = (st.area_climates_summary != prev_climates_summary_);
    prev_climates_summary_ = st.area_climates_summary;

    if (area_changed) {
      r.area.active_area_id = st.area_id;
      r.nav.ambient_bri_override_pct = -1;
      if (was_unassigned && r.nav.gui_page == PageId::AREA && r.nav.area_subpage == 1) {
        r.nav.area_subpage = 0;
        r.area.browse_mode = "entities";
      }
      r.slot_page_for(latter_rpc::SlotChannel::AREA_ENTITIES) = 1;
      area_cat_dock_page() = 0;
      eff.mark_dirty_full = true;
    } else if (area_cleared) {
      r.area.active_area_id.clear();
      r.nav.ambient_bri_override_pct = -1;
      eff.mark_dirty_full = true;
    } else if (area_icon_changed && r.nav.gui_page == PageId::HOME) {
      eff.mark_dirty_full = true;
    }

    if ((ambient_light_changed || area_changed) &&
        std::string_view(pref_auto_brightness_mode_cstr(prefs)) == "Ambient Light" &&
        !prefs.bedtime_active) {
      eff.sync_display_brightness = true;
      eff.sync_display_brightness_smooth = (r.nav.display_power_state == 0);
      if ((r.nav.quick_actions_open ||
           (r.nav.gui_page == PageId::SYSTEM && r.nav.system_menu_mode == 1 /* SystemMenuMode::DISPLAY */)) &&
          r.nav.display_power_state == 0 && !r.nav.is_hibernating) {
        eff.schedule_disp_update = true;
      }
    }

    sync_audio_session_media_observation(ctx.local_mp_playing, ctx.local_mp_paused, ctx.now_ms);

    const bool domains_changed = (st.available_domains != area_available_domains_csv());
    {
      area_available_domains_csv() = st.available_domains;
      std::string cats[8];
      const int cnt = collect_area_categories(cats);
      if (cnt <= 0) {
        r.area.domain_filter.clear();
        auto *eslots = r.slots_for(latter_rpc::SlotChannel::AREA_ENTITIES);
        for (size_t si = 0; si < DeviceRuntimeState::kSlotsPerPage; ++si) {
          eslots[si] = BrowseSlotItem{};
        }
        r.slot_page_for(latter_rpc::SlotChannel::AREA_ENTITIES) = 1;
        r.slot_total_pages_for(latter_rpc::SlotChannel::AREA_ENTITIES) = 1;
        area_cat_dock_page() = 0;
        if (domains_changed && r.nav.gui_page == PageId::AREA && r.nav.area_subpage == 0) {
          eff.mark_dirty_full = true;
        }
      } else {
        bool cur_ok = false;
        int act_idx = 0;
        for (int i = 0; i < cnt; i++) {
          if (cats[i] == r.area.domain_filter) {
            cur_ok = true;
            act_idx = i;
            break;
          }
        }
        if (area_changed || !cur_ok) {
          r.area.domain_filter = cats[0];
          act_idx = 0;
        }
        if ((area_changed || !cur_ok) && r.nav.gui_page == PageId::AREA && r.nav.area_subpage == 0) {
          r.slot_page_for(latter_rpc::SlotChannel::AREA_ENTITIES) = 1;
          eff.fetch_area_browse = true;
        }
        if (domains_changed && r.nav.gui_page == PageId::AREA && r.nav.area_subpage == 0) {
          eff.mark_dirty_full = true;
        }
        const int vis_slots = dock_slot_count_for(
            LATTER_SCREEN_W, LATTER_SCREEN_H, LATTER_ROUND_DISPLAY != 0,
            LATTER_PANEL_PPI, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);
        sync_mode_bar_window(area_cat_dock_page(), act_idx, cnt, vis_slots);
      }
    }

    if (!st.site_id.empty()) {
      latter_site_id() = st.site_id;
    }
    latter_ble_proxy() = st.ble_closest_proxy;

    if (trigger_alert_banner(st.alert_title, st.alert_message, st.alert_priority, st.alert_duration,
                             st.alert_camera_url, st.alert_id, ctx.now_ms, true, r.alert,
                             st.alert_camera_entity)) {
      const bool is_doorbell = !r.alert.camera_entity.empty() || !r.alert.camera_url.empty();
      const bool dnd_suppressed = should_suppress_alert_in_dnd(
          prefs.do_not_disturb, static_cast<int>(r.alert.priority_level), is_doorbell,
          prefs.dnd_allow_critical);
      const bool bedtime_suppressed =
          should_suppress_alert_in_bedtime(prefs.bedtime_active, r.alert.priority_level);
      const bool wake_blocked =
          (r.nav.display_power_state != 0) &&
          !should_wake_display_for_alert(prefs.notify_wake_policy, r.alert.priority_level, is_doorbell);
      if (dnd_suppressed || bedtime_suppressed || wake_blocked) {
        if (dnd_suppressed || wake_blocked || r.nav.display_power_state != 0) {
          r.alert.active = false;
        }
      } else {
        eff.alert_triggered = true;
        const bool chime_suppressed = should_suppress_alert_chime_in_dnd(
            prefs.do_not_disturb, static_cast<int>(r.alert.priority_level), is_doorbell,
            prefs.dnd_allow_critical);
        if (st.alert_chime && !chime_suppressed && !r.voice.active && !r.voice.tts_received) {
          eff.alert_chime = resolve_alert_chime(is_doorbell, r.alert.priority);
        }
      }
      if (r.alert.active && is_p4_live_doorbell_popup_enabled(prefs, cameras_state(), r.alert)) {
        r.cameras.doorbell_live_popup_active = true;
      } else {
        r.cameras.doorbell_live_popup_active = false;
      }
      if (r.alert.active && !r.alert.camera_url.empty() && !r.cameras.doorbell_live_popup_active) {
        eff.fetch_alert_camera = true;
      } else if (!r.alert.active) {
        r.alert.loaded_camera_url.clear();
        eff.release_alert_camera_art = true;
      }
    }

    bool wallpaper_changed = (st.wallpaper_url != prev_wallpaper_url_);
    prev_wallpaper_url_ = st.wallpaper_url;
    bool wallpaper_cleared = false;
    if (st.wallpaper_url.empty() || is_day_night_sky_wallpaper_url(st.wallpaper_url)) {
      if (!r.music.loaded_wallpaper_url.empty()) {
        r.music.loaded_wallpaper_url.clear();
        eff.stop_wallpaper_fetch = true;
        eff.release_wallpaper_art = true;
        eff.weather_sim_dirty = true;
        eff.ensure_anim_poller = true;
        wallpaper_cleared = true;
      } else if (wallpaper_changed) {
        eff.stop_wallpaper_fetch = true;
        eff.weather_sim_dirty = true;
        wallpaper_cleared = true;
      }
    } else if (r.nav.display_power_state == 0 && st.wallpaper_url != r.music.loaded_wallpaper_url) {
      eff.fetch_wallpaper = true;
    }

    if (st.screensaver_photo_url.empty()) {
      if (!r.music.loaded_screensaver_photo_url.empty()) {
        r.music.loaded_screensaver_photo_url.clear();
        eff.release_screensaver_photo_art = true;
        if (r.nav.display_power_state == 1 && !r.nav.is_hibernating) {
          eff.mark_dirty_full = true;
          eff.schedule_disp_update = true;
        }
      }
    } else if (r.nav.display_power_state == 1 && !r.nav.is_hibernating &&
               std::string_view(effective_screensaver_style_cstr(prefs, r, ctx.now_ms)) == "Photo Frame" &&
               st.screensaver_photo_url != r.music.loaded_screensaver_photo_url) {
      eff.fetch_screensaver_photo = true;
    }

    const bool now_dns_wp = is_day_night_sky_wallpaper_url(st.wallpaper_url);
    const bool dns_wp_changed = first_area_ctx || (now_dns_wp != prev_dns_wallpaper_);
    prev_dns_wallpaper_ = now_dns_wp;
    if (first_area_ctx || dns_wp_changed ||
        ((LATTER_IS_STATIONARY != 0) && (area_name_changed || area_icon_changed))) {
      schedule_hibernate_snapshot_save(ctx.now_ms);
    }

    if (r.nav.display_power_state == 0 && !r.nav.is_hibernating) {
      const int gp = r.nav.gui_page;
      const bool area_page_changed =
          area_changed || area_cleared || domains_changed || area_name_changed ||
          area_temp_changed || area_humidity_changed || climates_changed;
      if (wallpaper_cleared || wallpaper_changed || first_area_ctx) {
        eff.mark_dirty_full = true;
      }
      if (wallpaper_cleared || wallpaper_changed || first_area_ctx || r.alert.active ||
          (!r.nav.quick_actions_open &&
           (gp == 1 || gp == 4 || (gp == 6 && area_page_changed) || gp == 7 ||
            (gp == 10 && r.nav.time_subpage == 0) ||
            gp == PageId::PINNED || gp == PageId::CALENDAR || gp == PageId::WEATHER))) {
        if (!r.nav.quick_actions_open && gp == 1 && r.nav.home_subpage == 0) {
          eff.ensure_anim_poller = true;
        }
        eff.schedule_disp_update = true;
      }
    }
  }
}

void ProtoDomainReducer::reduce_home_hub_(const ProtoReduceContext &ctx, ProtoDomainEffects &eff) {
  (void)ctx;
  auto &r = runtime_state();
  const auto &hub = home_hub_state();
  int hh_tabs[kMaxHomeHubTabs]{};
  const int hh_cnt = collect_home_hub_tabs(hh_tabs, hub);
  if (hh_cnt > 0) {
    int active_slot = -1;
    for (int i = 0; i < hh_cnt; i++) {
      if (hh_tabs[i] == home_hub_tab()) {
        active_slot = i;
        break;
      }
    }
    if (active_slot < 0) {
      home_hub_tab() = hh_tabs[0];
      home_hub_mode_bar_page() = 0;
      if (r.nav.gui_page == PageId::HOME_HUB) eff.mark_dirty_full = true;
    } else {
      const int vis_slots = dock_slot_count_for(
          LATTER_SCREEN_W, LATTER_SCREEN_H, LATTER_ROUND_DISPLAY != 0,
          LATTER_PANEL_PPI, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);
      sync_mode_bar_window(home_hub_mode_bar_page(), active_slot, hh_cnt, vis_slots);
    }
  } else {
    home_hub_mode_bar_page() = 0;
    if (r.nav.gui_page == PageId::HOME_HUB) {
      eff.mark_dirty_full = true;
    }
  }
  r.area.alarm_state = hub.alarm_state;
  if (r.nav.display_power_state == 0 && !r.nav.is_hibernating && !r.nav.quick_actions_open) {
    const int gp = r.nav.gui_page;
    if (gp == PageId::HOME_HUB || gp == PageId::PINNED) {
      eff.schedule_disp_update = true;
    }
  }
}

void ProtoDomainReducer::reduce_cameras_(const ProtoReduceContext &ctx, ProtoDomainEffects &eff) {
  auto &r = runtime_state();
  const auto &prefs = persisted_prefs();
  const auto &cs = cameras_state();
  const bool first_cameras = !cameras_primed_;
  cameras_primed_ = true;

  const bool cams_changed =
      (cs.cameras_summary != prev_cameras_summary_) ||
      (cs.camera_stream_url != prev_camera_stream_url_);
  const bool ss_cams_changed = (cs.screensaver_cameras != prev_screensaver_cameras_);
  const bool talk_changed = (cs.doorbell_talk_state != prev_doorbell_talk_state_);
  prev_cameras_summary_ = cs.cameras_summary;
  prev_camera_stream_url_ = cs.camera_stream_url;
  prev_screensaver_cameras_ = cs.screensaver_cameras;
  prev_doorbell_talk_state_ = cs.doorbell_talk_state;

  if (cams_changed && is_camera_view_active(r)) {
    const auto &cams = resolved_camera_records(cs);
    const int c_cnt = static_cast<int>(cams.size());
    if (r.cameras.tab == CamerasTab::PINNED &&
        find_pinned_camera_index(cams.data(), c_cnt) < 0) {
      r.cameras.tab = CamerasTab::SINGLE;
    }
    if (c_cnt <= 1) {
      r.cameras.tab = CamerasTab::SINGLE;
    }
    if (prefs.camera_stream_mode == 2U || cs.camera_stream_url.empty()) {
      r.alert.loaded_camera_url.clear();
      r.cameras.loaded_snapshot_entity.clear();
      eff.fetch_on_demand_camera = true;
    } else {
      eff.sync_camera_stream = true;
    }
    eff.mark_dirty_full = true;
  } else if (is_camera_view_active(r) &&
             prefs.camera_stream_mode == 2U &&
             r.alert.loaded_camera_url.empty() &&
             (!cs.camera_snapshot_url.empty() || !cs.cameras_summary.empty())) {
    eff.fetch_on_demand_camera = true;
  } else if ((cams_changed || ss_cams_changed) &&
             is_screensaver_camera_active(r, prefs, cs, ctx.now_ms)) {
    r.alert.loaded_camera_url.clear();
    r.cameras.loaded_snapshot_entity.clear();
    r.cameras.loaded_snapshot_is_grid = false;
    eff.sync_camera_stream = true;
    if (screensaver_camera_uses_snapshots(r, prefs, cs)) {
      eff.fetch_on_demand_camera = true;
    }
    eff.mark_dirty_full = true;
    eff.schedule_disp_update = true;
  } else if (cams_changed && r.nav.display_power_state == 1 && !r.nav.is_hibernating &&
             std::string_view(effective_screensaver_style_cstr(prefs, r, ctx.now_ms)) == "Camera View" &&
             !is_screensaver_camera_active(r, prefs, cs, ctx.now_ms)) {
    // Camera pool went empty while on Camera View screensaver: stop stream and fall back to Clock Face.
    eff.sync_camera_stream = true;
    eff.mark_dirty_full = true;
    eff.schedule_disp_update = true;
  }

  intercom_session().sync_from_area_context(cs.doorbell_talk_state);

  const bool now_has_cameras = (count_configured_cameras(cs) > 0);
  const bool cameras_avail_changed = first_cameras || (now_has_cameras != prev_has_cameras_);
  prev_has_cameras_ = now_has_cameras;
  if (cameras_avail_changed) {
    ShortcutItem *dock_buf = dock_items_scratch();
    const int dock_cnt = collect_effective_dock_items(dock_buf, kMaxEffectiveDockItems);
    const int max_dock_pages = std::max(1, (dock_cnt + 3) / 4);
    if (home_dock_page() < 0 || home_dock_page() >= max_dock_pages) {
      home_dock_page() = std::max(0, max_dock_pages - 1);
    }
    schedule_hibernate_snapshot_save(ctx.now_ms);
  }

  if (r.nav.display_power_state == 0 && !r.nav.is_hibernating && !r.nav.quick_actions_open) {
    const int gp = r.nav.gui_page;
    if (cameras_avail_changed && gp == PageId::HOME) {
      eff.mark_dirty_full = true;
    }
    if (gp == PageId::CAMERAS || (gp == PageId::HOME && (cameras_avail_changed || talk_changed))) {
      if (gp == PageId::HOME && r.nav.home_subpage == 0) {
        eff.ensure_anim_poller = true;
      }
      eff.schedule_disp_update = true;
    }
  }
}

void ProtoDomainReducer::reduce_active_media_(const ProtoReduceContext &ctx, ProtoDomainEffects &eff) {
  auto &r = runtime_state();
  auto &prefs = persisted_prefs();
  {
    auto &ms = media_state();
    float prev_interp_pos = r.music.pos_base;
    if (r.music.pos_sync_time > 0 && prev_state_ == "playing") {
      prev_interp_pos += static_cast<float>(ctx.now_ms - r.music.pos_sync_time) / 1000.0f;
    }

    ms.playing = (ms.playback_state == MediaPlaybackState::Playing || ms.state == "playing");
    r.music.active_playback_media_type = ms.media_type;
    if (r.music.opt_pos_ms == 0U && ms.position >= 0.0f) {
      r.music.pos_base = ms.position;
      r.music.pos_sync_time = ctx.now_ms;
      ms.position_updated_ms = ctx.now_ms;
    }
    if (!ms.active_speaker.empty()) {
      if (!r.music.active_speaker_entity.empty() &&
          r.music.active_speaker_entity != ms.active_speaker &&
          media_state().last_speaker.empty()) {
        media_state().last_speaker = r.music.active_speaker_entity;
      }
      r.music.active_speaker_entity = ms.active_speaker;
    }

    sync_audio_session_media_observation(ctx.local_mp_playing, ctx.local_mp_paused, ctx.now_ms);

    if (!ms.speaker_name.empty()) {
      r.music.active_speaker_name = ms.speaker_name;
    } else if (ms.is_local) {
      r.music.active_speaker_name = (ctx.friendly_name != nullptr) ? ctx.friendly_name : "";
    } else if (!ms.active_speaker.empty()) {
      std::string s = ms.active_speaker;
      const size_t dot = s.find('.');
      if (dot != std::string::npos) s = s.substr(dot + 1);
      bool cap = true;
      for (size_t i = 0; i < s.length(); i++) {
        if (s[i] == '_') {
          s[i] = ' ';
          cap = true;
        } else if (cap) {
          s[i] = static_cast<char>(std::toupper(static_cast<unsigned char>(s[i])));
          cap = false;
        }
      }
      r.music.active_speaker_name = s;
    }

    if (ms.has_volume && ms.volume >= 0.0f && ms.volume <= 1.0f) {
      const int in_vol_pct =
          std::clamp(static_cast<int>(std::lround(ms.volume * 100.0f)), 0, 100);
      const int in_vol_half_pct =
          std::clamp(static_cast<int>(std::lround(ms.volume * 200.0f)), 0, 200);
      const bool local_vol_holdoff =
          ms.is_local && r.music.has_local_vol_tap &&
          (ms.active_speaker == prev_spk_) &&
          (static_cast<uint32_t>(ctx.now_ms - last_local_vol_tap_ms()) <=
           MusicRuntimeState::kVolHoldoffMs);
      if (!local_vol_holdoff) {
        r.music.has_local_vol_tap = false;
        remote_vol_pct() = in_vol_pct;
        remote_vol_half_pct() = in_vol_half_pct;
        const bool local_vol_differs =
            std::isnan(ctx.local_mp_volume) || std::fabs(ms.volume - ctx.local_mp_volume) >= 0.005f;
        if (ms.is_local && local_vol_differs) {
          eff.sync_local_volume = true;
          eff.local_volume_0_to_1 = ms.volume;
        }
      }
    }

    const bool track_changed = (ms.title != prev_title_) || (ms.artist != prev_artist_);
    if (ms.title != prev_title_) {
      r.music.action_feedback.clear();
      if (!ms.title.empty()) {
        music_queue_cleared() = false;
      }
    }

    const bool now_default_playing = ms.is_default_speaker && ms.playing;
    bool auto_opened_now = false;
    if (!active_media_primed_) {
      active_media_primed_ = true;
      prev_default_playing_ = now_default_playing;
    } else {
      if (prev_default_playing_ && !now_default_playing) {
        audio_session().note_local_playback_stopped();
      } else if (!prev_default_playing_ && now_default_playing) {
        const auto ao = try_auto_open_music_on_playback_start(
            r, ms, prefs, ctx.now_ms, ctx.pin_pad_open, ctx.local_album_art_w,
            /*is_local_play_event=*/false, ctx.last_touch_ms);
        if (ao.opened) {
          auto_opened_now = true;
          if (ao.wake_from_screensaver) eff.wake_from_screensaver = true;
          if (ao.mark_dirty_full) {
            eff.mark_dirty_full = true;
            eff.ensure_anim_poller = true;
            eff.schedule_disp_update = true;
          }
          if (ao.fetch_remote_art) eff.fetch_remote_art = true;
          if (ao.fetch_music_lyrics) eff.fetch_music_lyrics = true;
        }
      }
      prev_default_playing_ = now_default_playing;
    }

    if (!auto_opened_now && track_changed && r.nav.gui_page == PageId::MUSIC && !ms.title.empty()) {
      const bool is_speech = is_speech_media_type(ms.media_type);
      const std::string cur_key = build_music_track_key(ms.title, ms.artist);
      if (r.music.view == MusicView::LYRICS) {
        if (is_speech) {
          auto &lyr = r.music.lyrics;
          lyr.track_key = cur_key;
          lyr.loading = false;
          lyr.lines.clear();
          lyr.active_line_idx = -1;
          lyr.scroll_px = 0;
          lyr.target_scroll_px = 0;
          lyr.scroll_anim_start_ms = 0U;
          lyr.manual_override_until_ms = 0U;
          if (r.music.lyrics_auto_managed &&
              prefs.music_auto_open_enum() == MusicAutoOpenMode::Lyrics) {
            r.music.view = MusicView::NOW_PLAYING;
            r.music.lyrics_auto_fallback = true;
            r.music.sync_carousel_for_view();
            eff.mark_dirty_full = true;
          }
          if (r.nav.display_power_state == 0) {
            eff.schedule_disp_update = true;
          }
        } else if (r.music.lyrics.track_key == cur_key && !r.music.lyrics.loading) {
          if (r.music.lyrics.lines.empty() && r.music.lyrics_auto_managed &&
              prefs.music_auto_open_enum() == MusicAutoOpenMode::Lyrics) {
            r.music.view = MusicView::NOW_PLAYING;
            r.music.lyrics_auto_fallback = true;
            r.music.sync_carousel_for_view();
            eff.mark_dirty_full = true;
            if (r.nav.display_power_state == 0) {
              eff.schedule_disp_update = true;
            }
          }
        } else if (r.nav.display_power_state == 0) {
          auto &lyr = r.music.lyrics;
          lyr.track_key = cur_key;
          lyr.loading = true;
          lyr.lines.clear();
          lyr.active_line_idx = -1;
          lyr.scroll_px = 0;
          lyr.target_scroll_px = 0;
          lyr.scroll_anim_start_ms = 0U;
          lyr.manual_override_until_ms = 0U;
          eff.fetch_music_lyrics = true;
        }
      } else if (r.music.view == MusicView::NOW_PLAYING &&
                 r.music.lyrics_auto_managed && r.music.lyrics_auto_fallback &&
                 prefs.music_auto_open_enum() == MusicAutoOpenMode::Lyrics &&
                 !is_speech) {
        if (r.music.lyrics.track_key == cur_key && !r.music.lyrics.loading) {
          if (!r.music.lyrics.lines.empty()) {
            r.music.view = MusicView::LYRICS;
            r.music.lyrics_auto_fallback = false;
            r.music.sync_carousel_for_view();
            eff.mark_dirty_full = true;
            if (r.nav.display_power_state == 0) {
              eff.ensure_anim_poller = true;
              eff.schedule_disp_update = true;
            }
          }
        } else if (r.nav.display_power_state == 0) {
          // Stay on Now Playing while checking whether the new track has lyrics;
          // reconcile_lyrics_auto_view() flips back to Lyrics iff non-empty lyrics arrive.
          eff.fetch_music_lyrics = true;
        }
      }
    }

    if (ms.art_url.empty()) {
      if (!r.music.loaded_art_url.empty()) {
        r.music.loaded_art_url.clear();
        eff.stop_remote_art_fetch = true;
        eff.release_remote_art = true;
      }
    } else if (r.nav.display_power_state == 0 && r.nav.gui_page == PageId::MUSIC &&
               std::string_view(pref_album_art_style_cstr(prefs)) != "None" &&
               (!ms.is_local || ctx.local_album_art_w == 0) &&
               ms.art_url != r.music.loaded_art_url) {
      if (ms.art_url != prev_art_ || !ctx.remote_art_fetch_running) {
        eff.fetch_remote_art = true;
      }
    }

    const bool pos_jumped = (ms.position >= 0.0f) && (std::fabs(ms.position - prev_interp_pos) > 2.5f);
    const bool vol_changed =
        (remote_vol_pct() != prev_vol_pct_) ||
        (remote_vol_half_pct() != prev_vol_half_pct_);
    const bool mute_changed = (ms.muted != prev_muted_);
    const bool non_vol_media_changed =
        (ms.title != prev_title_) ||
        (ms.artist != prev_artist_) ||
        (ms.album != prev_album_) ||
        (ms.state != prev_state_) ||
        (ms.active_speaker != prev_spk_) ||
        (ms.speaker_name != prev_spk_name_) ||
        (ms.art_url != prev_art_) ||
        (ms.is_local != prev_is_local_) ||
        (ms.shuffle != prev_shuffle_) ||
        (ms.repeat_mode != prev_repeat_mode_) ||
        (ms.favorite != prev_favorite_) ||
        (ms.queue_count != prev_queue_count_) ||
        (ms.media_caps != prev_media_caps_) ||
        pos_jumped;
    const bool media_ui_changed = non_vol_media_changed || vol_changed || mute_changed;

    const bool qa_struct_changed =
        (ms.state != prev_state_) ||
        (ms.active_speaker != prev_spk_) ||
        (ms.speaker_name != prev_spk_name_) ||
        (ms.is_local != prev_is_local_) ||
        (ms.media_caps != prev_media_caps_);

    prev_title_ = ms.title;
    prev_artist_ = ms.artist;
    prev_album_ = ms.album;
    prev_state_ = ms.state;
    prev_spk_ = ms.active_speaker;
    prev_spk_name_ = ms.speaker_name;
    prev_art_ = ms.art_url;
    prev_is_local_ = ms.is_local;
    prev_vol_pct_ = remote_vol_pct();
    prev_vol_half_pct_ = remote_vol_half_pct();
    prev_shuffle_ = ms.shuffle;
    prev_repeat_mode_ = ms.repeat_mode;
    prev_muted_ = ms.muted;
    prev_favorite_ = ms.favorite;
    prev_queue_count_ = ms.queue_count;
    prev_media_caps_ = ms.media_caps;

    if (media_ui_changed && r.nav.display_power_state == 0) {
      if (r.nav.quick_actions_open) {
        if (qa_struct_changed) {
          eff.mark_dirty_full = true;
          eff.schedule_disp_update = true;
        } else if ((vol_changed || mute_changed) &&
                   quick_actions_controls_remote_volume(r, ms, ctx.now_ms)) {
          eff.schedule_qa_vol_band = true;
        }
      } else if (r.nav.gui_page == PageId::HOME || r.nav.gui_page == PageId::MUSIC) {
        if (r.nav.gui_page == PageId::MUSIC && r.music.takeover == MusicTakeover::VOLUME &&
            (vol_changed || mute_changed)) {
          if (!non_vol_media_changed && !mute_changed) {
            eff.schedule_music_vol_band = true;
          } else {
            eff.mark_dirty_full = true;
            eff.schedule_disp_update = true;
          }
        } else {
          if (r.nav.gui_page == PageId::HOME && r.nav.home_subpage == 0) {
            eff.ensure_anim_poller = true;
          }
          eff.throttled_disp_update = true;
        }
      }
    }
  }
}

void ProtoDomainReducer::reduce_remote_config_(const ProtoReduceContext &ctx, ProtoDomainEffects &eff) {
  auto &r = runtime_state();
  auto &prefs = persisted_prefs();
  {
    const auto &rem = remote_state();
    // Causal session-ack guard: while actively in PageId::REMOTE with populated slots, hold back
    // any pre-pin empty remote_config packed before HA observed remote_active=1. When all remotes
    // are genuinely removed in Studio, HA echoes session_active=1 with empty slots and exits cleanly.
    const bool hold_active_remote_slots =
        (r.nav.gui_page == PageId::REMOTE) &&
        !r.nav.is_hibernating &&
        rem.slots_summary.empty() &&
        !rem.session_active &&
        has_any_configured_remote();
    if (hold_active_remote_slots) {
      return;
    }
    parse_latter_remote_slots_summary(rem.slots_summary);
    const bool now_has_remote = has_any_configured_remote();
    const bool first_remote_cfg = !remote_cfg_primed_;
    const bool remote_avail_changed = first_remote_cfg || (now_has_remote != prev_has_remote_);
    remote_cfg_primed_ = true;
    prev_has_remote_ = now_has_remote;
    r.remote.active_slot = resolve_active_remote_slot(rem.active_slot);
    if (remote_avail_changed) {
      ShortcutItem *dock_buf = dock_items_scratch();
      const int dock_cnt = collect_effective_dock_items(dock_buf, kMaxEffectiveDockItems);
      const int max_dock_pages = std::max(1, (dock_cnt + 3) / 4);
      if (home_dock_page() < 0 || home_dock_page() >= max_dock_pages) {
        home_dock_page() = std::max(0, max_dock_pages - 1);
      }
      schedule_hibernate_snapshot_save(ctx.now_ms);
    }

    const bool slot_changed = (r.remote.active_slot != prev_remote_slot_);
    prev_remote_slot_ = r.remote.active_slot;
    r.remote.vol_target_name = rem.vol_target_name;
    r.remote.vol_caps = rem.vol_caps;
    r.remote.remote_caps = rem.remote_caps;
    if (r.remote.dictation_active && (slot_changed || !remote_has_mic_slot(r))) {
      cancel_remote_dictation("", ctx.now_ms, r);
      audio_arbitrator().cancel_echo_gate();
      r.voice.intercom_turn = false;
      r.audio.abort_va_now();
      r.audio.sync_audio_hw_now(kHwHintNone);
    }
    if (slot_changed) {
      r.remote.has_local_vol_tap = false;
      r.remote.last_local_vol_tap_ms = 0U;
    }
    const bool guard_open =
        !r.remote.has_local_vol_tap ||
        (static_cast<uint32_t>(ctx.now_ms - r.remote.last_local_vol_tap_ms) >
         RemoteRuntimeState::kVolHoldoffMs);
    const bool vol_confirmed =
        r.remote.has_local_vol_tap &&
        (((rem.vol_caps & kRemVolHalfStep) != 0U)
             ? (rem.vol_half_pct == r.remote.vol_half_pct)
             : (rem.vol_pct == r.remote.vol_pct)) &&
        (rem.vol_muted == r.remote.vol_muted);
    if (slot_changed || guard_open || vol_confirmed) {
      r.remote.has_local_vol_tap = false;
      r.remote.vol_pct = rem.vol_pct;
      r.remote.vol_half_pct = rem.vol_half_pct;
      r.remote.vol_muted = rem.vol_muted;
    }

    if (!now_has_remote && r.nav.gui_page == PageId::REMOTE) {
      eff.navigate_home_from_remote = true;
    } else if (now_has_remote &&
               std::string_view(pref_start_screen_cstr(prefs)) == "Remote" &&
               ctx.last_touch_ms == 0U &&
               r.nav.gui_page != PageId::REMOTE) {
      eff.navigate_start_screen_remote = true;
    }

    if (!r.nav.quick_actions_open &&
        (r.nav.gui_page == PageId::REMOTE ||
         (r.nav.gui_page == PageId::HOME && remote_avail_changed))) {
      eff.mark_dirty_full = true;
      if (r.nav.display_power_state == 0 && !r.nav.is_hibernating) {
        if (r.nav.gui_page == PageId::HOME && r.nav.home_subpage == 0) {
          eff.ensure_anim_poller = true;
        }
        eff.schedule_disp_update = true;
      }
    }
  }
}

void ProtoDomainReducer::reduce_other_domains_(std::string_view sv_dom, const ProtoReduceContext &ctx,
                                               ProtoDomainEffects &eff) {
  auto &r = runtime_state();
  auto &prefs = persisted_prefs();
  if (sv_dom == "weather_forecast") {
    const bool sun_changed = (weather_state().sun_state != prev_sun_);
    if (sun_changed) {
      prev_sun_ = weather_state().sun_state;
      eff.sync_display_brightness = true;
      eff.sync_display_brightness_smooth = (r.nav.display_power_state == 0);
      eff.mark_dirty_full = true;
    }
    eff.weather_sim_dirty = true;
    eff.reset_ambient_frame_ms = true;
    const bool weather_page =
        (r.nav.gui_page == PageId::HOME || r.nav.gui_page == PageId::WEATHER ||
         r.nav.gui_page == PageId::CLOCK);
    if (r.nav.display_power_state == 0 && !r.nav.is_hibernating &&
        (sun_changed || (weather_page && !r.nav.quick_actions_open))) {
      eff.mark_dirty_full = true;
      if (!r.nav.quick_actions_open) {
        eff.ensure_anim_poller = true;
      }
      eff.schedule_disp_update = true;
    }
  } else if (sv_dom == "calendar_agenda") {
    const bool meta_changed =
        !prev_calendars_meta_.empty() && (calendar_state().calendars_meta != prev_calendars_meta_);
    prev_calendars_meta_ = calendar_state().calendars_meta;
    if (meta_changed) {
      r.cal.draft_cal_idx = 0U;
      if (r.nav.gui_page != PageId::CALENDAR) {
        calendar_window_store().window_start_ymd = 0;
      }
    }
    if (!r.nav.quick_actions_open && r.nav.display_power_state == 0 &&
        (r.nav.gui_page == PageId::HOME || r.nav.gui_page == PageId::CALENDAR)) {
      if (r.nav.gui_page == PageId::HOME && r.nav.home_subpage == 0) {
        eff.ensure_anim_poller = true;
      }
      if (r.nav.gui_page == PageId::CALENDAR && meta_changed) {
        eff.mark_dirty_full = true;
      }
      eff.schedule_disp_update = true;
    }
  } else if (sv_dom == "device_prefs") {
    const int tot_tools_pg = std::max(1, active_tools_launcher_page_count(prefs));
    if (r.nav.tools_menu_page < 0 || r.nav.tools_menu_page >= tot_tools_pg) {
      r.nav.tools_menu_page = std::max(0, tot_tools_pg - 1);
    }
    const int tot_games = active_games_launcher_count(prefs);
    if (tot_games <= 0) {
      r.nav.game_carousel_idx = 0;
    } else if (r.nav.game_carousel_idx < 0 || r.nav.game_carousel_idx >= tot_games) {
      r.nav.game_carousel_idx = std::max(0, tot_games - 1);
    }
    eff.apply_device_prefs_effects = true;
  } else if (sv_dom == "shortcuts") {
    ShortcutItem *dock_buf = dock_items_scratch();
    const int dock_cnt = collect_effective_dock_items(dock_buf, kMaxEffectiveDockItems);
    const int max_dock_pages = std::max(1, (dock_cnt + 3) / 4);
    if (home_dock_page() < 0 || home_dock_page() >= max_dock_pages) {
      home_dock_page() = std::max(0, max_dock_pages - 1);
    }
    const int tot_pinned_pages = pinned_total_pages();
    if (r.nav.pinned_menu_page < 0 || r.nav.pinned_menu_page >= tot_pinned_pages) {
      r.nav.pinned_menu_page = std::max(0, tot_pinned_pages - 1);
    }
    schedule_hibernate_snapshot_save(ctx.now_ms);
    if (!r.nav.quick_actions_open && (r.nav.gui_page == PageId::HOME || r.nav.gui_page == PageId::PINNED)) {
      eff.mark_dirty_full = true;
      if (r.nav.display_power_state == 0 && !r.nav.is_hibernating) {
        if (r.nav.gui_page == PageId::HOME && r.nav.home_subpage == 0) {
          eff.ensure_anim_poller = true;
        }
        eff.schedule_disp_update = true;
      }
    }
  }
}

ProtoDomainEffects ProtoDomainReducer::reduce(std::string_view sv_dom,
                                              const ProtoReduceContext &ctx) {
  ProtoDomainEffects eff{};
  if (sv_dom == "area_context") {
    reduce_area_context_(ctx, eff);
  } else if (sv_dom == "home_hub") {
    reduce_home_hub_(ctx, eff);
  } else if (sv_dom == "cameras") {
    reduce_cameras_(ctx, eff);
  } else if (sv_dom == "active_media") {
    reduce_active_media_(ctx, eff);
  } else if (sv_dom == "remote_config") {
    reduce_remote_config_(ctx, eff);
  } else {
    reduce_other_domains_(sv_dom, ctx, eff);
  }
  return eff;
}

ProtoDomainReducer &proto_domain_reducer() noexcept {
  static ProtoDomainReducer inst;
  return inst;
}

// ==============================================================================
// 2. TimerAlarmController — Unified Multi-Timer, VA Timer & Scheduled Alarm Engine
// ==============================================================================

bool TimerAlarmController::check_auto_silence_(uint32_t now_ms) noexcept {
  auto &rs = runtime_state();
  if (!rs.alarms.ringing && !rs.timers.ringing) {
    ringing_started_ms_ = 0U;
    return false;
  }
  if (ringing_started_ms_ == 0U) {
    stamp_ringing_start_(now_ms);
    return false;
  }
  if (static_cast<uint32_t>(now_ms - ringing_started_ms_) >= kAutoSilenceMs) {
    rs.alarms.ringing = false;
    rs.timers.ringing = false;
    ringing_started_ms_ = 0U;
    return true;
  }
  return false;
}

bool TimerAlarmController::should_redraw_va_timer_(const DeviceRuntimeState &rs) noexcept {
  if (rs.voice.active || !rs.voice.status_text.empty() || rs.nav.display_power_state != 0) {
    return false;
  }
  return (rs.nav.gui_page == PageId::TIME && rs.nav.time_subpage == 1) ||
         (rs.nav.gui_page == PageId::HOME && (rs.nav.home_subpage == 0 || rs.nav.home_subpage == 2));
}

bool TimerAlarmController::is_showcase_timer_slot_(const DeviceRuntimeState &rs, int slot_idx) noexcept {
  return slot_idx == 0 && rs.showcase.active && rs.showcase.timer_owned;
}

void TimerAlarmController::note_cancelled_va_id(std::string_view id) noexcept {
  if (id.empty()) return;
  for (int i = 0; i < kMaxTimers; ++i) {
    if (cancelled_va_ids_[i] == id) return;
  }
  cancelled_va_ids_[cancelled_va_head_ % kMaxTimers].assign(id.data(), id.size());
  cancelled_va_head_ = static_cast<uint8_t>((cancelled_va_head_ + 1U) % kMaxTimers);
}

void TimerAlarmController::clear_cancelled_va_id_(std::string_view id) noexcept {
  if (id.empty()) return;
  for (int i = 0; i < kMaxTimers; ++i) {
    if (cancelled_va_ids_[i] == id) {
      cancelled_va_ids_[i].clear();
    }
  }
}

bool TimerAlarmController::was_cancelled_va_id_(std::string_view id) const noexcept {
  if (id.empty()) return false;
  for (int i = 0; i < kMaxTimers; ++i) {
    if (cancelled_va_ids_[i] == id) return true;
  }
  return false;
}

void TimerAlarmController::note_finished_va_id_(std::string_view id, uint32_t now_ms) noexcept {
  if (id.empty()) return;
  const uint32_t stamp = (now_ms == 0U) ? 1U : now_ms;
  for (int i = 0; i < kMaxTimers; ++i) {
    if (finished_va_ids_[i] == id) {
      finished_va_ms_[i] = stamp;
      return;
    }
  }
  const int idx = static_cast<int>(finished_va_head_ % kMaxTimers);
  finished_va_ids_[idx].assign(id.data(), id.size());
  finished_va_ms_[idx] = stamp;
  finished_va_head_ = static_cast<uint8_t>((finished_va_head_ + 1U) % kMaxTimers);
}

bool TimerAlarmController::was_recently_finished_va_id_(std::string_view id, uint32_t now_ms) const noexcept {
  if (id.empty()) return false;
  const uint32_t stamp = (now_ms == 0U) ? 1U : now_ms;
  for (int i = 0; i < kMaxTimers; ++i) {
    if (finished_va_ids_[i] == id && finished_va_ms_[i] != 0U &&
        static_cast<uint32_t>(stamp - finished_va_ms_[i]) <= kFinishedDedupeMs) {
      return true;
    }
  }
  return false;
}

void TimerAlarmController::toggle_slot_run(int slot_idx, uint32_t now_ms) {
  auto &rs = runtime_state();
  const int t_cnt = std::clamp<int>(rs.timers.active_count, 1, kMaxTimers);
  if (slot_idx < 0 || slot_idx >= t_cnt) return;
  auto &s = timer_slots()[slot_idx];
  const uint32_t stamp = (now_ms == 0U) ? 1U : now_ms;
  const bool showcase_slot = is_showcase_timer_slot_(rs, slot_idx);

  if (!s.running && !s.paused) {
    s.id.clear();
    s.running = true;
    s.paused = false;
    s.remaining_sec = s.duration_sec;
    s.target_ms = now_ms + static_cast<uint32_t>(s.duration_sec) * 1000U;
    s.last_local_edit_ms = stamp;
    if (!showcase_slot) {
      s.pending_ha_adopt = true;
      s.pending_adopt_ms = stamp;
      latter_core::emit_timer_action("start", slot_idx, "", s.duration_sec, 0, s.name);
    }
  } else if (s.running) {
    s.running = false;
    s.paused = true;
    const int32_t rem_ms = static_cast<int32_t>(s.target_ms - now_ms);
    s.remaining_sec = (rem_ms > 0) ? ((rem_ms + 999) / 1000) : 0;
    s.last_local_edit_ms = stamp;
    if (!showcase_slot) {
      latter_core::emit_timer_action("pause", slot_idx, s.id, s.duration_sec, 0, s.name);
    }
  } else {
    s.running = true;
    s.paused = false;
    s.target_ms = now_ms + static_cast<uint32_t>(s.remaining_sec) * 1000U;
    s.last_local_edit_ms = stamp;
    if (!showcase_slot) {
      latter_core::emit_timer_action("resume", slot_idx, s.id, s.duration_sec, 0, s.name);
    }
  }
  sync_multi_timer_state();
  latter_core::check_and_emit_timer_alarm_state(now_ms);
}

void TimerAlarmController::add_time_to_slot(int slot_idx, int delta_sec, uint32_t now_ms) {
  auto &rs = runtime_state();
  const int t_cnt = std::clamp<int>(rs.timers.active_count, 1, kMaxTimers);
  if (slot_idx < 0 || slot_idx >= t_cnt || delta_sec <= 0) return;
  auto &s = timer_slots()[slot_idx];
  if (!s.running && !s.paused) return;

  int cur_rem = s.remaining_sec;
  if (s.running) {
    const int32_t rem_ms = static_cast<int32_t>(s.target_ms - now_ms);
    cur_rem = (rem_ms > 0) ? ((rem_ms + 999) / 1000) : 0;
  }
  const int next_rem = std::min(36000, cur_rem + delta_sec);
  const int applied = next_rem - cur_rem;
  s.remaining_sec = next_rem;
  if (s.running) {
    s.target_ms = now_ms + static_cast<uint32_t>(next_rem) * 1000U;
  }
  s.duration_sec = std::max(s.duration_sec, s.remaining_sec);
  s.last_local_edit_ms = (now_ms == 0U) ? 1U : now_ms;
  if (applied > 0 && !is_showcase_timer_slot_(rs, slot_idx)) {
    latter_core::emit_timer_action("add_time", slot_idx, s.id, s.duration_sec, applied, s.name);
  }
  sync_multi_timer_state();
  latter_core::check_and_emit_timer_alarm_state(now_ms);
}

void TimerAlarmController::reset_or_cancel_slot(int slot_idx, uint32_t now_ms) {
  auto &rs = runtime_state();
  const int t_cnt = std::clamp<int>(rs.timers.active_count, 1, kMaxTimers);
  if (slot_idx < 0 || slot_idx >= t_cnt) return;
  auto &s = timer_slots()[slot_idx];
  const bool showcase_slot = is_showcase_timer_slot_(rs, slot_idx);

  if (s.running || s.paused) {
    const std::string old_id = s.id;
    const bool had_pending = s.pending_ha_adopt;
    if (!old_id.empty()) {
      note_cancelled_va_id(old_id);
    }
    s.id.clear();
    s.pending_ha_adopt = false;
    s.pending_adopt_ms = 0U;
    s.last_local_edit_ms = 0U;
    s.running = false;
    s.paused = false;
    s.remaining_sec = s.duration_sec;
    if ((!old_id.empty() || had_pending) && !showcase_slot) {
      latter_core::emit_timer_action("cancel", slot_idx, old_id, s.duration_sec, 0, s.name);
    }
  } else {
    s.name.clear();
    s.id.clear();
    s.pending_ha_adopt = false;
    s.pending_adopt_ms = 0U;
    s.last_local_edit_ms = 0U;
    s.duration_sec = (slot_idx + 1) * 300;
    s.remaining_sec = s.duration_sec;
  }
  sync_multi_timer_state();
  latter_core::check_and_emit_timer_alarm_state(now_ms);
}

TimerTickEffects TimerAlarmController::tick_timers_250ms(uint32_t now_ms) {
  TimerTickEffects eff{};
  auto &rs = runtime_state();

  if (rs.timers.running) {
    auto *slots = timer_slots();
    bool any_expired = false;
    std::string exp_name;
    bool sec_changed = false;

    const int t_cnt = std::clamp<int>(rs.timers.active_count, 1, kMaxTimers);
    for (int i = 0; i < t_cnt; i++) {
      if (!slots[i].running) continue;
      const int32_t rem_ms = static_cast<int32_t>(slots[i].target_ms - now_ms);
      if (rem_ms <= 0) {
        if (i == 0 && rs.showcase.timer_owned) {
          if (rs.showcase.is_active(now_ms)) {
            const int dur_s = std::clamp(slots[0].duration_sec, 5, 3600);
            slots[0].duration_sec = dur_s;
            slots[0].remaining_sec = dur_s;
            slots[0].target_ms = now_ms + static_cast<uint32_t>(dur_s) * 1000U;
          } else {
            // Showcase TTL already expired before tick_showcase_engine ran; stop silently (never ring).
            slots[0].running = false;
            slots[0].paused = false;
            slots[0].remaining_sec = slots[0].duration_sec;
            slots[0].target_ms = 0U;
          }
          sec_changed = true;
        } else {
          if (!slots[i].id.empty()) {
            note_finished_va_id_(slots[i].id, now_ms);
            slots[i].id.clear();
          }
          slots[i].pending_ha_adopt = false;
          slots[i].pending_adopt_ms = 0U;
          slots[i].last_local_edit_ms = 0U;
          slots[i].running = false;
          slots[i].paused = false;
          slots[i].remaining_sec = slots[i].duration_sec;  // Preserve duration for 1-tap reuse!
          exp_name = slots[i].name;
          any_expired = true;
        }
      } else {
        const int rem = (rem_ms + 999) / 1000;
        if (rem != slots[i].remaining_sec) {
          slots[i].remaining_sec = rem;
          sec_changed = true;
        }
      }
    }

    sync_multi_timer_state();

    if (any_expired) {
      if (rs.nav.home_subpage == 2) {
        rs.nav.home_subpage = 0;
      }
      rs.timers.va_timer_name = exp_name;
      rs.timers.ringing = true;
      stamp_ringing_start_(now_ms);
      eff.any_expired = true;
      return eff;
    }

    eff.sec_changed = sec_changed;
  }

  eff.auto_silenced = check_auto_silence_(now_ms);
  return eff;
}

AlarmTickEffects TimerAlarmController::tick_alarms_1s(bool time_valid, uint32_t now_epoch,
                                                      int hour, int minute, int second,
                                                      int day_of_week, uint32_t now_ms) {
  AlarmTickEffects eff{};
  eff.auto_silenced = check_auto_silence_(now_ms);
  if (eff.auto_silenced || !time_valid) {
    return eff;
  }

  auto &rs = runtime_state();
  auto &prefs = persisted_prefs();

  // 1. Snooze expiration check
  if (rs.alarms.snooze_until > 0 && now_epoch >= rs.alarms.snooze_until) {
    if (rs.nav.home_subpage == 2) {
      rs.nav.home_subpage = 0;
    }
    rs.alarms.snooze_until = 0;
    const int a_cnt = std::min<int>(prefs.alarm_count, kMaxAlarms);
    if (rs.alarms.snoozed_alarm_slot >= 1 && rs.alarms.snoozed_alarm_slot <= a_cnt) {
      rs.alarms.ringing_idx = rs.alarms.snoozed_alarm_slot;
    }
    rs.alarms.snoozed_alarm_slot = 0;
    rs.alarms.ringing = true;
    stamp_ringing_start_(now_ms);
    eff.snooze_fired = true;
    return eff;
  }

  // 2. Edge-triggered scheduled alarms check (45s window within target minute)
  const uint32_t em = now_epoch / 60U;
  if (second >= 0 && second < 45 && em != rs.alarms.last_fired_epoch_min) {
    auto check_alarm = [&](const PersistedAlarmPref &ap) -> bool {
      if (!ap.enabled) return false;
      if (hour != static_cast<int>(ap.hour) || minute != static_cast<int>(ap.minute)) return false;
      // Recurrence: 0=Daily, 1=Weekdays, 2=Weekends, 3=Once
      // ESPHome ESPTime::day_of_week: 1=SUN, 2=MON, ..., 6=FRI, 7=SAT
      if (ap.recurrence == 1) {
        if (day_of_week < 2 || day_of_week > 6) return false;
      } else if (ap.recurrence == 2) {
        if (day_of_week != 1 && day_of_week != 7) return false;
      }
      return true;
    };

    const int a_cnt = std::min<int>(prefs.alarm_count, kMaxAlarms);
    int trig_idx = 0;
    bool need_save = false;
    for (int i = 0; i < a_cnt; i++) {
      if (check_alarm(prefs.alarms[i])) {
        trig_idx = i + 1;
        if (prefs.alarms[i].recurrence == 3) {
          prefs.alarms[i].enabled = false;  // Once: auto-disable
          need_save = true;
        }
        break;
      }
    }

    if (trig_idx > 0) {
      if (need_save) {
        latter_core::sync_local_pref_key_edit(latter_core::PrefKey::ALARMS_SUMMARY);
        eff.prefs_saved = true;
      }
      if (rs.nav.home_subpage == 2) {
        rs.nav.home_subpage = 0;
      }
      rs.alarms.last_fired_epoch_min = em;
      rs.alarms.ringing = true;
      rs.alarms.ringing_idx = trig_idx;
      if (rs.alarms.snoozed_alarm_slot == trig_idx) {
        rs.alarms.snooze_until = 0;
        rs.alarms.snoozed_alarm_slot = 0;
      }
      stamp_ringing_start_(now_ms);
      eff.triggered_idx = trig_idx;
    }
  }

  return eff;
}

VaTimerEffects TimerAlarmController::on_va_timer_started(const std::string &id,
                                                         const std::string &name,
                                                         int total_sec, int left_sec,
                                                         bool is_active, uint32_t now_ms) {
  VaTimerEffects eff{};
  auto &rs = runtime_state();
  clear_cancelled_va_id_(id);
  upsert_voice_timer_slot(id, name, total_sec, left_sec, is_active, now_ms);
  rs.timers.va_timer_name = name;
  sync_multi_timer_state();
  rs.timers.ringing = false;
  if (!rs.alarms.ringing) ringing_started_ms_ = 0U;
  latter_core::check_and_emit_timer_alarm_state(now_ms);
  eff.schedule_disp = should_redraw_va_timer_(rs);
  return eff;
}

VaTimerEffects TimerAlarmController::on_va_timer_updated(const std::string &id,
                                                         const std::string &name,
                                                         int total_sec, int left_sec,
                                                         bool is_active, uint32_t now_ms) {
  VaTimerEffects eff{};
  const auto &rs = runtime_state();
  upsert_voice_timer_slot(id, name, total_sec, left_sec, is_active, now_ms);
  sync_multi_timer_state();
  latter_core::check_and_emit_timer_alarm_state(now_ms);
  eff.schedule_disp = should_redraw_va_timer_(rs);
  return eff;
}

VaTimerEffects TimerAlarmController::on_va_timer_cancelled(const std::string &id,
                                                           const std::string &name,
                                                           uint32_t now_ms) {
  VaTimerEffects eff{};
  auto &rs = runtime_state();
  auto *slots = timer_slots();
  const int t_cnt = std::clamp<int>(rs.timers.active_count, 1, kMaxTimers);
  if (!id.empty()) {
    note_cancelled_va_id(id);
  }
  for (int i = 0; i < t_cnt; i++) {
    const bool id_match = (!id.empty() && slots[i].id == id);
    const bool name_match = (id.empty() && slots[i].id.empty() && !name.empty() && slots[i].name == name);
    if (id_match || name_match) {
      slots[i].id.clear();
      slots[i].pending_ha_adopt = false;
      slots[i].pending_adopt_ms = 0U;
      slots[i].last_local_edit_ms = 0U;
      slots[i].running = false;
      slots[i].paused = false;
      slots[i].remaining_sec = slots[i].duration_sec;
    }
  }
  sync_multi_timer_state();
  if (rs.nav.home_subpage == 2 && !rs.timers.running) {
    rs.nav.home_subpage = 0;
  }
  const bool was_ringing = rs.timers.ringing;
  rs.timers.ringing = false;
  if (!rs.alarms.ringing) ringing_started_ms_ = 0U;
  latter_core::check_and_emit_timer_alarm_state(now_ms);
  eff.stop_sound = was_ringing;
  eff.schedule_disp = should_redraw_va_timer_(rs);
  return eff;
}

VaTimerEffects TimerAlarmController::on_va_timer_finished(const std::string &id,
                                                          const std::string &name,
                                                          uint32_t now_ms) {
  VaTimerEffects eff{};
  if (!id.empty() && (was_cancelled_va_id_(id) || was_recently_finished_va_id_(id, now_ms))) {
    return eff;
  }
  auto &rs = runtime_state();
  auto *slots = timer_slots();
  const int t_cnt = std::clamp<int>(rs.timers.active_count, 1, kMaxTimers);
  std::string fired_name = name;
  bool matched_slot = false;
  bool matched_running = false;
  for (int i = 0; i < t_cnt; i++) {
    const bool id_match = (!id.empty() && slots[i].id == id);
    const bool name_match = (id.empty() && slots[i].id.empty() && !name.empty() && slots[i].name == name);
    if (id_match || name_match) {
      matched_slot = true;
      matched_running = matched_running || slots[i].running;
      if (fired_name.empty()) fired_name = slots[i].name;
      slots[i].id.clear();
      slots[i].pending_ha_adopt = false;
      slots[i].pending_adopt_ms = 0U;
      slots[i].last_local_edit_ms = 0U;
      slots[i].running = false;
      slots[i].paused = false;
      slots[i].remaining_sec = slots[i].duration_sec;  // Keep duration & name saved as a reusable preset!
    }
  }
  sync_multi_timer_state();
  if (matched_slot && !matched_running) {
    latter_core::check_and_emit_timer_alarm_state(now_ms);
    eff.schedule_disp = should_redraw_va_timer_(rs);
    return eff;
  }
  if (!id.empty()) {
    note_finished_va_id_(id, now_ms);
  }
  if (rs.nav.home_subpage == 2) {
    rs.nav.home_subpage = 0;
  }
  if (!rs.timers.ringing) {
    rs.timers.va_timer_name = fired_name;
    rs.timers.ringing = true;
    stamp_ringing_start_(now_ms);
    eff.fire_alert = true;
  }
  latter_core::check_and_emit_timer_alarm_state(now_ms);
  return eff;
}

bool TimerAlarmController::snooze_active_alarm(bool time_valid, uint32_t now_epoch,
                                               uint32_t now_ms) noexcept {
  auto &rs = runtime_state();
  if (!rs.alarms.ringing) return false;
  const int a_cnt = std::min<int>(persisted_prefs().alarm_count, kMaxAlarms);
  rs.alarms.snoozed_alarm_slot =
      (rs.alarms.ringing_idx >= 1 && rs.alarms.ringing_idx <= a_cnt) ? rs.alarms.ringing_idx : 1;
  rs.alarms.snooze_until = (time_valid ? now_epoch : (now_ms / 1000U)) + kSnoozeSeconds;
  rs.alarms.ringing = false;
  if (!rs.timers.ringing) ringing_started_ms_ = 0U;
  return true;
}

bool TimerAlarmController::dismiss_ringing() noexcept {
  auto &rs = runtime_state();
  if (!rs.timers.ringing && !rs.alarms.ringing && !rs.alarms.find_my_active) {
    return false;
  }
  rs.timers.ringing = false;
  rs.alarms.ringing = false;
  rs.alarms.snoozed_alarm_slot = 0;
  rs.alarms.find_my_active = false;
  ringing_started_ms_ = 0U;
  return true;
}

TimerAlarmController &timer_alarm_controller() noexcept {
  static TimerAlarmController inst;
  return inst;
}

// ==============================================================================
// 3. Deterministic Runtime State & Controller Reset
// ==============================================================================

void reset_runtime_state(bool preserve_hooks) {
  auto &rt = runtime_state();
  const auto saved_boot_chk = rt.hw_boot_battery_check;
  const auto saved_init_pmu = rt.hw_init_pmu;
  const auto saved_poll_pmu = rt.hw_poll_pmu_1s;
  const auto saved_key_pressed = rt.hw_pwr_key_pressed;
  const auto saved_upd_batt = rt.hw_update_batt_level;
  const auto saved_imu_pm = rt.hw_set_imu_power_mode;
  const auto saved_bl_lvl = rt.hw_set_backlight_level;
  const auto saved_pwr_press = rt.on_pwr_key_press;
  const auto saved_pwr_rel = rt.on_pwr_key_release;
  const auto saved_usb_chg = rt.on_usb_power_changed;
  const auto saved_batt_stat = rt.on_battery_status_updated;
  const auto saved_batt_samp = rt.on_battery_sample_updated;
  const auto saved_mot_poll = rt.on_motion_poller_changed;
  const auto saved_wom_wake = rt.on_imu_wom_wake;
  const auto saved_audio = rt.audio;

  reinit_in_place(rt);
  if (preserve_hooks) {
    rt.hw_boot_battery_check = saved_boot_chk;
    rt.hw_init_pmu = saved_init_pmu;
    rt.hw_poll_pmu_1s = saved_poll_pmu;
    rt.hw_pwr_key_pressed = saved_key_pressed;
    rt.hw_update_batt_level = saved_upd_batt;
    rt.hw_set_imu_power_mode = saved_imu_pm;
    rt.hw_set_backlight_level = saved_bl_lvl;
    rt.on_pwr_key_press = saved_pwr_press;
    rt.on_pwr_key_release = saved_pwr_rel;
    rt.on_usb_power_changed = saved_usb_chg;
    rt.on_battery_status_updated = saved_batt_stat;
    rt.on_battery_sample_updated = saved_batt_samp;
    rt.on_motion_poller_changed = saved_mot_poll;
    rt.on_imu_wom_wake = saved_wom_wake;
    rt.audio = saved_audio;
  }

  reinit_in_place(link_state());
  reinit_in_place(home_hub_state());
  reinit_in_place(area_ctx_state());
  reinit_in_place(cameras_state());
  reinit_in_place(media_state());
  reinit_in_place(remote_state());
  reinit_in_place(weather_state());
  reinit_in_place(calendar_state());
  reset_calendar_window_store();
  reinit_in_place(shortcuts_state());
  reinit_in_place(device_prefs_state());
  reset_zeroed_persisted_prefs(persisted_prefs());
  clamp_prefs_to_capabilities(persisted_prefs());
  proto_mismatch_warn_count() = 0;

  reinit_in_place(va_display_restore());
  radio_boost_until_ms() = 0U;
  screen_off_tap_state().reset();
  bedtime_schedule_tracker().reset();
  reinit_in_place(latter_core::timer_alarm_sync_tracker());
  latter_rpc::clear_pin_session_key();

  audio_session().reset();
  audio_arbitrator().reset();
  audio_1s_supervisor().reset();
  intercom_session().reset();
  display_lifecycle().reset();
  proto_domain_reducer().reset();
  timer_alarm_controller().reset();
  camera_supervisor_controller().reset();
  boot_timing_reset();

  auto &rpc = latter_rpc::rpc_state();
  void *saved_sink_ctx = rpc.sink_ctx;
  auto saved_sink_fn = rpc.sink_fn;
  reinit_in_place(rpc);
  if (preserve_hooks) {
    rpc.sink_ctx = saved_sink_ctx;
    rpc.sink_fn = saved_sink_fn;
  }
  (void)latter_rpc::rpc_state();  // Re-seed boot_id

#if !LATTER_HAS_ESP_PREFS
  reset_hibernate_snapshot_for_test();
#endif
}

// ==============================================================================
// 4. API Session Helpers, Remote Screen Brightness & Profiler Window Reset
// ==============================================================================

void apply_api_ha_connected_state(uint32_t now_ms) {
  auto &r = runtime_state();
  boot_timing_note(BootMilestone::API_HA, now_ms);
  reset_hello_sync_on_connect();
  auto &hs = hello_sync_state();
  if (device_prefs_state().epoch != 0U) hs.synced_domains_mask |= kBootSyncDomPrefs;
  if (area_ctx_state().epoch != 0U) hs.synced_domains_mask |= kBootSyncDomArea;
  if (shortcuts_state().epoch != 0U) hs.synced_domains_mask |= kBootSyncDomShortcuts;
  mark_hello_in_flight(true, now_ms);
  link_state().ha_connected = true;
  link_state().ha_actions_pending = true;
  link_state().last_ha_connect_ms = (now_ms == 0U) ? 1U : now_ms;
  r.alert.last_seen_alert_id = -1;
  invalidate_published_display_state(r);
}

void apply_api_ha_disconnected_state(bool is_ha, uint32_t now_ms) {
  link_report_api_disconnected(is_ha, now_ms);
  if (is_ha && link_report().ha_clients == 0U) {
    link_state().ha_connected = false;
    link_state().ha_actions_pending = false;
    link_state().last_ha_disconnect_ms = (now_ms == 0U) ? 1U : now_ms;
    mark_hello_in_flight(false);
    latter_rpc::clear_pin_session_key();
    runtime_state().nav.settings_pin_unlocked = false;
  }
}

bool apply_remote_screen_brightness_cmd(std::string_view sv_cmd,
                                        uint32_t now_ms,
                                        bool panel_is_on,
                                        bool &out_need_wake,
                                        bool time_valid,
                                        int time_hour) {
  out_need_wake = false;
  static constexpr std::string_view kPrefix = "set_screen_bri:";
  if (sv_cmd.size() <= kPrefix.size() || !sv_cmd.starts_with(kPrefix)) {
    return false;
  }
  const std::string_view pct_sv = sv_cmd.substr(kPrefix.size());
  if (pct_sv.empty()) {
    return false;
  }
  int parsed_pct = 0;
  for (char ch : pct_sv) {
    if (ch < '0' || ch > '9') {
      return false;
    }
    if (parsed_pct <= 1000) {
      parsed_pct = parsed_pct * 10 + (ch - '0');
    }
  }
  const int pct = std::clamp(parsed_pct, 1, 100);
  auto &r = runtime_state();
  r.nav.bench_raw_bri = -1;
  const auto &prefs = persisted_prefs();
  const auto bri = resolve_active_brightness_target(
      prefs, weather_state().sun_state, time_valid, time_hour,
      area_ctx_state().area_ambient_pct, r.nav.ambient_bri_override_pct);
  if (bri.kind == ActiveBrightnessTargetKind::AMBIENT ||
      bri.kind == ActiveBrightnessTargetKind::AMBIENT_OVERRIDE) {
    r.nav.ambient_bri_override_pct = static_cast<int8_t>(pct);
  } else {
    r.nav.ambient_bri_override_pct = -1;
    uint32_t bri_eff = 0U;
    (void)record_local_pref_edit(bri.pref_key, std::to_string(pct), now_ms, bri_eff);
  }
  invalidate_published_display_state(r);
  out_need_wake = (r.nav.display_power_state != 0) || !panel_is_on;
  return true;
}

void reset_flight_recorder_window(uint32_t now_ms) noexcept {
  auto &fr = flight_recorder();
  fr.window_frames = 0U;
  fr.window_render_us = 0U;
  fr.max_render_us = 0U;
  fr.slow_frames = 0U;
  fr.last_summary_ms = now_ms;
}

// ==============================================================================
// 5. CameraSupervisorController — 250 ms Camera & Doorbell Popup Supervisor
// ==============================================================================

CameraSupervisorActions CameraSupervisorController::step_250ms(uint32_t now_ms,
                                                                 bool touch_active,
                                                                 bool pin_pad_open) {
  CameraSupervisorActions act{};
  auto &rs = runtime_state();
  const auto &prefs = persisted_prefs();
  const auto &cs = cameras_state();
  const bool cam_active_now = is_camera_view_active(rs);
  const bool live_popup_now = rs.alert.active && rs.cameras.doorbell_live_popup_active;
  const bool ss_cam_now = is_screensaver_camera_active(rs, prefs, cs, now_ms);
  const bool stream_vis_now = is_camera_stream_visible(rs, pin_pad_open, now_ms);

  if (!stream_vis_now && video_client().is_active()) {
    act.stop_video = true;
  }

  if (ss_cam_now && stream_vis_now) {
    const bool snap_only = screensaver_camera_uses_snapshots(rs, prefs, cs);
    if (!snap_only) {
      if (!video_client().is_active() && (now_ms - rs.cameras.last_stream_sync_ms >= 1000U)) {
        act.sync_stream = true;
      }
    } else {
      if (video_client().is_active()) {
        act.stop_video = true;
      }
      const bool on_battery = (LATTER_IS_STATIONARY == 0) && !rs.hw_usb_connected;
#if LATTER_HAS_HW_JPEG
      constexpr uint32_t kDockedSnapMs = 500U;
#else
      constexpr uint32_t kDockedSnapMs = 900U;
#endif
      const uint32_t refresh_ms = on_battery ? 5000U : kDockedSnapMs;
      const uint32_t stale_ms = std::max<uint32_t>(refresh_ms + 4000U, 9000U);
      const uint32_t elapsed_cam_ms = now_ms - last_cam_live_fetch_ms();
      const uint32_t backoff_until = cam_error_backoff_until_ms();
      const bool in_backoff =
          (backoff_until != 0U) && (static_cast<int32_t>(now_ms - backoff_until) < 0);
      if (!in_backoff &&
          ((!cam_download_in_progress() && elapsed_cam_ms >= refresh_ms) ||
           (elapsed_cam_ms >= stale_ms))) {
        last_cam_live_fetch_ms() = now_ms;
        act.fetch_snapshot = true;
      }
    }
    return act;
  }

  const bool screen_ok = (rs.nav.display_power_state == 0) && !rs.nav.is_hibernating &&
                         !rs.nav.ota_in_progress && !rs.alarms.ringing &&
                         !rs.timers.ringing && !rs.alarms.find_my_active;
  if (!screen_ok || (!cam_active_now && !live_popup_now)) {
    return act;
  }

  if (cam_active_now) {
    if (!cam_intercom_status().empty() && rs.intercom.cam_status_ms > 0U &&
        (now_ms - rs.intercom.cam_status_ms > 2500U)) {
      cam_intercom_status().clear();
      act.schedule_disp = true;
    }

    // Configurable auto-hide HUD on Single / Carousel / Pinned (0 = Always On; never hides while talking, listening, or quick-reply open)
    const uint32_t cam_hud_ms = prefs.camera_hud_timeout_ms();
    const bool hud_tab = (rs.cameras.tab == CamerasTab::SINGLE ||
                          rs.cameras.tab == CamerasTab::CAROUSEL ||
                          rs.cameras.tab == CamerasTab::PINNED);
    if (hud_tab) {
      if (cam_hud_ms == 0U) {
        if (!rs.cameras.hud_active) {
          rs.cameras.hud_active = true;
          act.mark_dirty_full = true;
          act.schedule_disp = true;
        }
      } else if (rs.cameras.hud_active && !rs.cameras.quick_reply_open &&
                 !cam_call_active() && !cam_listen_active() &&
                 !rs.voice.intercom_turn && !touch_active &&
                 (now_ms - rs.cameras.hud_timer >= cam_hud_ms)) {
        rs.cameras.hud_active = false;
        act.mark_dirty_full = true;
        act.schedule_disp = true;
      }
    }

    // Automatic Carousel dwell rotation
    if (rs.cameras.tab == CamerasTab::CAROUSEL &&
        !rs.cameras.carousel_paused && !rs.cameras.quick_reply_open &&
        !pin_pad_open && !rs.nav.quick_actions_open && !rs.nav.shortcut_confirm.open &&
        !touch_active) {
      const auto &cams = resolved_camera_records(cs);
      std::vector<int> car_idx;
      const int car_cnt = collect_carousel_camera_indices(cams.data(), static_cast<int>(cams.size()), car_idx);
      const uint32_t dwell_ms = prefs.camera_carousel_interval_ms();
      if (car_cnt > 1 && (now_ms - rs.cameras.carousel_last_advance_ms >= dwell_ms)) {
        rs.cameras.carousel_idx = (rs.cameras.carousel_idx + 1) % car_cnt;
        rs.cameras.carousel_last_advance_ms = now_ms;
        act.sync_stream = true;
        if (prefs.camera_stream_mode == 2U || cs.camera_stream_url.empty()) {
          act.release_snapshot_art = true;
          rs.alert.loaded_camera_url.clear();
          act.fetch_snapshot = true;
        }
        act.mark_dirty_full = true;
        act.schedule_disp = true;
      }
    }

    // IMU landscape auto-rotate on non-square rectangular panels (respects manual 90° override until gravity crosses)
    if constexpr (!LATTER_ROUND_DISPLAY && LATTER_HAS_IMU && (LATTER_SCREEN_W != LATTER_SCREEN_H)) {
      if ((rs.cameras.tab == CamerasTab::SINGLE || rs.cameras.tab == CamerasTab::PINNED) &&
          !rs.cameras.quick_reply_open) {
        const float ax = rs.hw_accel_x;
        const float ay = rs.hw_accel_y;
        if (!std::isnan(ax) && !std::isnan(ay) && (std::abs(ax) > 0.15f || std::abs(ay) > 0.15f)) {
          const bool want_land = (std::abs(ax) > 0.68f && std::abs(ay) < 0.42f);
          const bool want_port = (std::abs(ay) > 0.68f && std::abs(ax) < 0.42f);
          if (want_land || want_port) {
            const bool imu_land = want_land;
            const bool crossed = !rs.cameras.has_imu_orient || (imu_land != rs.cameras.last_imu_landscape);
            rs.cameras.has_imu_orient = true;
            rs.cameras.last_imu_landscape = imu_land;
            if (crossed && rs.cameras.manual_orient_override) {
              rs.cameras.manual_orient_override = false;
            }
            if (!rs.cameras.manual_orient_override && (imu_land != rs.cameras.landscape_mode)) {
              rs.cameras.landscape_mode = imu_land;
              act.sync_stream = true;
              if (prefs.camera_stream_mode == 2U || cs.camera_stream_url.empty()) {
                act.release_snapshot_art = true;
                act.fetch_snapshot = true;
              }
              act.mark_dirty_full = true;
              act.schedule_disp = true;
            }
          }
        }
      }
    }

    // Keep live video stream synced (or fall back to paced snapshots ONLY in Snapshots mode)
    const bool snap_only = (prefs.camera_stream_mode == 2U) || cs.camera_stream_url.empty();
    if (!snap_only && stream_vis_now) {
      if (!video_client().is_active() && (now_ms - rs.cameras.last_stream_sync_ms >= 1000U)) {
        act.sync_stream = true;
      }
    } else if (snap_only && stream_vis_now) {
#if LATTER_HAS_HW_JPEG
      constexpr uint32_t kCamRefreshMs = 500U;
#else
      constexpr uint32_t kCamRefreshMs = 900U;
#endif
      const uint32_t elapsed_cam_ms = now_ms - last_cam_live_fetch_ms();
      const uint32_t backoff_until = cam_error_backoff_until_ms();
      const bool in_backoff =
          (backoff_until != 0U) && (static_cast<int32_t>(now_ms - backoff_until) < 0);
      if (!in_backoff &&
          ((!cam_download_in_progress() && elapsed_cam_ms >= kCamRefreshMs) ||
           (elapsed_cam_ms >= 4500U))) {
        last_cam_live_fetch_ms() = now_ms;
        act.fetch_snapshot = true;
      }
    }
  } else if (live_popup_now && stream_vis_now && !video_client().is_active() &&
             (now_ms - rs.cameras.last_stream_sync_ms >= 1000U)) {
    act.sync_stream = true;
  }

  return act;
}

CameraSupervisorController &camera_supervisor_controller() noexcept {
  static CameraSupervisorController inst;
  return inst;
}

// ==============================================================================
// 6. 1 s Power Supervisor Evaluator (Games/Tools/RTH/DisplayLifecycle/Hibernate)
// ==============================================================================

PowerSupervisor1sActions evaluate_power_supervisor_1s(uint32_t now_ms,
                                                      const PowerSupervisor1sInputs &in) {
  PowerSupervisor1sActions act{};
  auto &rs = runtime_state();
  const auto &prefs = persisted_prefs();
  const bool showcase_active_1s = rs.showcase.is_active(now_ms);
  const uint32_t last_user_act_ms =
      std::max<uint32_t>(last_screen_wake_ms(), in.last_touch_ms);

  const uint32_t touch_idle_ms = (now_ms > last_user_act_ms) ? (now_ms - last_user_act_ms) : 0U;

  if (rs.nav.display_power_state == 0 && !showcase_active_1s && touch_idle_ms > 0U) {
    if (rs.nav.active_game > 0 && touch_idle_ms >= 180000U) {
      ESP_LOGD("power", "Game untouched for 3 min: exiting to launcher so screen can sleep");
      rs.nav.active_game = 0;
      act.stop_alarm_sound = true;
      display_lifecycle().note_activity(now_ms);
      act.note_activity = true;
    }
    const bool popup_intercom_active =
        rs.alert.active && (cam_call_active() || cam_listen_active() || cam_intercom_ptt_active());
    if (!rs.hw_usb_connected &&
        ((rs.nav.gui_page == PageId::TOOLS &&
          (rs.nav.tools_subpage == ToolsSubpage::FLASHLIGHT || rs.nav.tools_subpage == ToolsSubpage::LEVEL)) ||
         popup_intercom_active) &&
        touch_idle_ms >= 300000U) {
      ESP_LOGD("power", "Tool/Intercom untouched on battery for 5 min: exiting to idle");
      if (popup_intercom_active) {
        intercom_session().stop_call_with_hw(now_ms);
      } else {
        rs.nav.tools_subpage = 0;
      }
      act.sync_brightness = true;
      display_lifecycle().note_activity(now_ms);
      act.note_activity = true;
    }
  }

  const uint32_t rth_ms = return_to_home_timeout_ms(prefs);
  const bool media_playing_1s =
      rs.audio.local_mp_playing() || (media_state().state == "playing");
  const bool cam_busy_1s =
      cam_call_active() || cam_listen_active() || cam_intercom_ptt_active();
  if (!in.touch_active && rs.nav.display_power_state != 2 && rth_ms > 0U &&
      touch_idle_ms >= rth_ms &&
      should_return_to_home_on_idle(rs, prefs, media_playing_1s, cam_busy_1s)) {
    ESP_LOGD("power", "Idle exceeded Return to Home timeout (%s): returning to Home",
             pref_return_to_home_timeout_cstr(prefs));
    act.navigate_home = true;
    act.apply_power_policy = true;
  } else if (!in.touch_active && rs.nav.display_power_state == 0 &&
             !showcase_active_1s && rs.nav.quick_actions_open &&
             touch_idle_ms >= quick_actions_idle_timeout_ms(prefs)) {
    ESP_LOGD("power", "Quick Actions idle exceeded timeout: closing overlay");
    rs.nav.clear_quick_actions();
    act.dismiss_quick_actions = true;
  }

  const bool camera_keep_awake =
      is_camera_view_active(rs) &&
      ((LATTER_IS_STATIONARY != 0) || rs.hw_usb_connected || (touch_idle_ms < 300000U));
  const bool active_tool_awake =
      !act.navigate_home &&
      ((rs.nav.gui_page == PageId::TOOLS &&
        (rs.nav.tools_subpage == ToolsSubpage::FLASHLIGHT || rs.nav.tools_subpage == ToolsSubpage::LEVEL)) ||
       camera_keep_awake);
  const bool in_hand_hold =
      (touch_idle_ms < 90000U) &&
      should_in_hand_block_sleep(
          !rs.hw_usb_connected && !rs.audio.speaker_enabled() && rs.hw_pickup_detected);
  const bool voice_or_announce_busy =
      rs.voice.active || rs.audio.va_running() || rs.voice.tts_received ||
      rs.audio.announcement_running();
  const bool alert_or_stopwatch_busy =
      rs.stopwatch.running || rs.timers.ringing || rs.alarms.ringing ||
      rs.alarms.find_my_active || rs.alert.active;
  const bool hibernate_blocked =
      rs.nav.is_hibernating || rs.hw_usb_connected || rs.nav.ota_in_progress ||
      showcase_active_1s ||
      rs.audio.local_mp_playing() ||
      rs.stopwatch.running || rs.timers.running || rs.timers.ringing ||
      rs.alarms.ringing || rs.alarms.find_my_active || voice_or_announce_busy ||
      cam_busy_1s || (rs.nav.active_game > 0);

  DisplaySupervisorInputs dl_in{};
  dl_in.is_stationary = (LATTER_IS_STATIONARY != 0);
  dl_in.has_battery = (LATTER_HAS_BATTERY != 0);
  dl_in.usb_connected = rs.hw_usb_connected;
  dl_in.screensaver_mode = prefs.screensaver_mode;
  dl_in.idle_timeout_ms = clamp_idle_timeout_for_bedtime(
      (LATTER_IS_STATIONARY != 0 || rs.hw_usb_connected)
          ? prefs.docked_idle_timeout_ms()
          : prefs.battery_screen_timeout_ms(),
      prefs.bedtime_active);
  dl_in.hibernate_timeout_ms = prefs.battery_hibernate_timeout_ms();
  dl_in.wake_greeting_enabled = prefs.wake_greeting && !prefs.bedtime_active;
  dl_in.bedtime_active = prefs.bedtime_active;
  dl_in.panel_brightness_on = in.panel_brightness_on;
  dl_in.is_hibernating = rs.nav.is_hibernating;
  dl_in.ota_in_progress = rs.nav.ota_in_progress;
  dl_in.voice_or_announce_busy = voice_or_announce_busy;
  dl_in.alert_or_stopwatch_busy = alert_or_stopwatch_busy;
  dl_in.in_hand_hold = in_hand_hold;
  dl_in.active_tool_awake = active_tool_awake;
  dl_in.active_game_running = (rs.nav.active_game != 0);
  dl_in.hibernate_blocked = hibernate_blocked;
  dl_in.showcase_active = showcase_active_1s;

  const auto dl_act = display_lifecycle().evaluate_1s(
      now_ms, dl_in, rs.nav.display_power_state, rs.nav.sleep_start_time,
      rs.nav.standby_entered_ms, rs.nav.wake_greeting_pending);
  if (dl_act.turn_screen_off_now) {
    act.turn_screen_off = true;
  } else if (dl_act.enter_standby_now) {
    act.enter_standby = true;
  }
#if LATTER_HAS_BATTERY
  if (dl_act.start_hibernate_countdown_now) {
    ESP_LOGD("power", "Inactivity with screen off exceeded %s: starting hibernation countdown",
             pref_battery_hibernate_timeout_cstr(prefs));
    battery_model().hib_reason = HibernateReason::IDLE;
    act.start_hibernate_countdown = true;
  }
#endif

  return act;
}

}  // namespace latter_core
