#pragma once
#include <cstdint>
#include <optional>
#include <string>
namespace esphome::media_player {
enum MediaPlayerState : uint8_t {
  MEDIA_PLAYER_STATE_NONE = 0,
  MEDIA_PLAYER_STATE_IDLE = 1,
  MEDIA_PLAYER_STATE_PLAYING = 2,
  MEDIA_PLAYER_STATE_PAUSED = 3,
  MEDIA_PLAYER_STATE_ANNOUNCING = 4,
};
enum MediaPlayerCommand : uint8_t {
  MEDIA_PLAYER_COMMAND_PLAY = 0,
  MEDIA_PLAYER_COMMAND_PAUSE = 1,
  MEDIA_PLAYER_COMMAND_STOP = 2,
};
class MediaPlayerCall {
 public:
  MediaPlayerCall &set_command(MediaPlayerCommand cmd) { cmd_ = cmd; return *this; }
  MediaPlayerCall &set_media_url(const std::string &) { return *this; }
  MediaPlayerCall &set_volume(float) { return *this; }
  MediaPlayerCall &set_announcement(bool) { return *this; }
  const std::optional<MediaPlayerCommand> &get_command() const { return cmd_; }
  void perform() {}
 private:
  std::optional<MediaPlayerCommand> cmd_{MEDIA_PLAYER_COMMAND_PLAY};
};
class MediaPlayer {
 public:
  virtual ~MediaPlayer() = default;
  MediaPlayerState state{MEDIA_PLAYER_STATE_IDLE};
  float volume{0.5f};
  MediaPlayerCall make_call() { return {}; }
};
}  // namespace esphome::media_player
