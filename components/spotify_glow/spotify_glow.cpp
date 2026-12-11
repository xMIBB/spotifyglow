#include "spotify_glow.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace esphome::spotify_glow {

using tessera::CardColor;
using tessera::Font;
namespace ui = tessera::ui;

namespace {
constexpr uint32_t PAUSE = 1, SEEK = 2, PREVIOUS = 16, NEXT = 32, PLAY = 16384;
constexpr uint32_t MUSIC_ICON = 0xF0387, PLAY_ICON = 0xF040A, PAUSE_ICON = 0xF03E4;
constexpr uint32_t PREVIOUS_ICON = 0xF04AE, NEXT_ICON = 0xF04AD;
constexpr theme::Role PALETTES[][2] = {
    {theme::ENERGY_BATTERY_OUT, theme::CHART_1}, {theme::ENERGY_SOLAR, theme::ENERGY_RETURN},
    {theme::MARK_PURPLE, theme::CHART_1}, {theme::MARK_BLUE, theme::ENERGY_RETURN},
    {theme::MARK_GREEN, theme::ENERGY_BATTERY_OUT}, {theme::ENERGY_BATTERY_IN, theme::ENERGY_RETURN},
};

struct Box {
  int x = 0, y = 0, w = 0, h = 0;

  void place(lv_obj_t *object) const {
    lv_obj_set_pos(object, x, y);
    lv_obj_set_size(object, w, h);
  }

  bool contains(int px, int py) const {
    return px >= x && px < x + w && py >= y && py < y + h;
  }
};

struct Key {
  Box box;
  lv_obj_t *surface = nullptr;
  lv_obj_t *icon = nullptr;
};

lv_obj_t *label(lv_obj_t *parent, Font font, theme::Role color, int x, int y, int width,
                lv_text_align_t align = LV_TEXT_ALIGN_LEFT) {
  auto *object = ui::label(parent, font, color);
  lv_obj_set_width(object, width);
  lv_obj_set_pos(object, x, y);
  lv_obj_set_style_text_align(object, align, 0);
  return object;
}

void set_visible(lv_obj_t *object, bool visible) {
  if (visible) lv_obj_remove_flag(object, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(object, LV_OBJ_FLAG_HIDDEN);
}

unsigned palette_for(const char *track) {
  uint32_t hash = 2166136261u;
  for (; *track; ++track) hash = (hash ^ static_cast<uint8_t>(*track)) * 16777619u;
  return hash % (sizeof(PALETTES) / sizeof(PALETTES[0]));
}

std::string time_label(float seconds) {
  const int whole = static_cast<int>(seconds);
  char timestamp[20];
  std::snprintf(timestamp, sizeof(timestamp), "%d:%02d", whole / 60, whole % 60);
  return timestamp;
}
}  // namespace

class PlayerTile : public tessera::Tile {
 public:
  explicit PlayerTile(const tessera::Plugin *plugin) : plugin_(plugin) {}

  void create(const tessera::TileContext &c) override {
    entity_ = c.entity;
    const bool compact = c.height < ui::px(200);
    const int margin = ui::px(compact ? 6 : 12);
    const int gap = ui::px(compact ? 3 : 8);
    const int body_h = ui::line_height(Font::BODY);
    const int key_size = ui::mm(compact ? 7 : 8);
    const int seek_height = compact ? ui::px(14) : ui::mm(7);
    const int inner_w = c.width - margin * 2;
    const int inner_h = c.height - margin * 2;
    const bool wide = inner_w * 100 >= inner_h * (c.full ? 96 : 130);
    const Font title_font = compact ? Font::BODY : c.full ? Font::HEADLINE : Font::TITLE;
    const Font icon_font = compact ? Font::ICON_SMALL : Font::ICON;
    const int title_h = ui::line_height(title_font);
    const int heading_h = compact ? 0 : body_h + gap / 2;
    const int time_h = compact ? 0 : body_h;
    const int controls_h = heading_h + title_h + body_h + gap * 2 + seek_height + time_h + key_size;
    const bool wants_lyrics = (c.options["lyrics"] | "")[0] != '\0';
    const bool show_lyrics = wants_lyrics && !compact && inner_h >= controls_h + body_h * 2 + gap * 2;
    const int lyric_h = show_lyrics ? body_h * 2 + gap : 0;
    const int player_h = controls_h + lyric_h;
    const int max_wide_art = std::min(inner_w * 43 / 100, inner_w - key_size * 3 - gap * 4);
    const int available_art = wide ? std::min(inner_h, max_wide_art) : inner_h - player_h - gap;
    const int art_size = std::min(inner_w, std::max(0, available_art));
    const bool show_art = art_size >= ui::mm(8);
    const int art_x = wide ? margin : (c.width - art_size) / 2;
    const int art_y = wide ? (c.height - art_size) / 2 : margin;
    const int player_x = wide && show_art ? art_x + art_size + gap * 2 : margin;
    const int player_w = c.width - margin - player_x;
    const int player_y = wide || !show_art ? std::max(margin, (c.height - player_h) / 2) : art_y + art_size + gap;
    const auto align = wide ? LV_TEXT_ALIGN_LEFT : LV_TEXT_ALIGN_CENTER;

    background_ = ui::block(c.parent, theme::INSTRUMENT);
    Box{0, 0, c.width, c.height}.place(background_);
    lv_obj_set_style_bg_grad_dir(background_, LV_GRAD_DIR_VER, 0);
    if (show_art) create_art(background_, {art_x, art_y, art_size, art_size});

    if (!compact) {
      status_ = label(background_, Font::BODY, theme::INSTRUMENT_GLOW, player_x, player_y, player_w, align);
    }
    const int title_y = player_y + heading_h;
    title_ = label(background_, title_font, theme::INSTRUMENT_INK, player_x, title_y, player_w, align);
    artist_ = label(background_, Font::BODY, theme::INSTRUMENT_INK, player_x, title_y + title_h, player_w, align);
    ui::marquee(title_);
    ui::marquee(artist_);

    const int seek_y = title_y + title_h + body_h + gap;
    seek_box_ = {player_x, seek_y, player_w, seek_height};
    seek_target_ = ui::block(background_, theme::INSTRUMENT);
    seek_box_.place(seek_target_);
    lv_obj_set_style_bg_opa(seek_target_, LV_OPA_TRANSP, 0);
    ui::takes_taps(seek_target_);

    const int track_h = std::max(3, ui::px(4));
    track_ = ui::block(seek_target_, theme::INSTRUMENT_MUTED);
    Box{0, (seek_height - track_h) / 2, player_w, track_h}.place(track_);
    fill_ = ui::block(track_, theme::INSTRUMENT_GLOW);
    Box{0, 0, 1, track_h}.place(fill_);

    const int time_y = seek_y + seek_height;
    if (!compact) {
      elapsed_ = label(background_, Font::BODY, theme::INSTRUMENT_INK, player_x, time_y, player_w / 2);
      duration_label_ = label(background_, Font::BODY, theme::INSTRUMENT_INK, player_x + player_w / 2, time_y,
                              player_w - player_w / 2, LV_TEXT_ALIGN_RIGHT);
    }
    const int key_y = time_y + time_h + gap;
    const int spacing = std::min(key_size + gap, (player_w - key_size) / 2);
    const int key_x = player_x + (player_w - key_size) / 2;
    create_key(previous_, {key_x - spacing, key_y, key_size, key_size}, PREVIOUS_ICON, icon_font, false);
    create_key(play_, {key_x, key_y, key_size, key_size}, PLAY_ICON, icon_font, true);
    create_key(next_, {key_x + spacing, key_y, key_size, key_size}, NEXT_ICON, icon_font, false);

    if (show_lyrics) {
      lyric_ = ui::text(background_, Font::BODY, theme::INSTRUMENT_GLOW);
      Box{player_x, key_y + key_size + gap, player_w, body_h * 2}.place(lyric_);
      lv_obj_set_style_text_align(lyric_, LV_TEXT_ALIGN_CENTER, 0);
    }
    on_theme();
  }

  void on_state(JsonObjectConst data) override {
    const auto attrs = data["attributes"].as<JsonObjectConst>();
    const char *state = data["state"] | "";
    const bool connected = *state && std::strcmp(state, "unavailable") && std::strcmp(state, "unknown");
    playing_ = connected && std::strcmp(state, "playing") == 0;
    const bool paused = connected && std::strcmp(state, "paused") == 0;
    const bool buffering = connected && std::strcmp(state, "buffering") == 0;
    const char *title = attrs["media_title"] | "";
    const bool has_track = (playing_ || paused || buffering) && *title;
    const char *track = attrs["media_content_id"] | "";
    features_ = connected ? (attrs["supported_features"] | 0u) : 0u;
    duration_ = has_track ? (attrs["media_duration"] | 0.f) : 0.f;
    position_ = std::max(0.f, attrs["media_position"] | 0.f);
    updated_at_ = attrs["media_position_updated_at"] | 0u;
    seekable_ = duration_ > 0 && (features_ & SEEK);

    const auto palette = has_track ? palette_for(*track ? track : title) : 0;
    if (palette_ != palette) {
      palette_ = palette;
      paint_background();
    }
    const char *status = playing_ ? "playing" : paused ? "paused" : "buffering";
    if (status_) ui::set_text(status_, has_track ? plugin_->text(status) : "");
    ui::set_text(title_, has_track ? title : plugin_->text(!*state ? "choose" : !connected ? "offline" : "idle"));
    ui::set_text(artist_, has_track ? (attrs["media_artist"] | "") : connected ? plugin_->text("start") : "");
    if (art_) {
      if (!has_track) set_visible(art_icon_, true);
      ui::set_picture(art_, has_track ? "cover:" + std::string(entity_.c_str()) : "", tessera::Fit::COVER);
    }

    set_visible(previous_.surface, features_ & PREVIOUS);
    set_visible(play_.surface, features_ & (playing_ ? PAUSE : PLAY));
    set_visible(next_.surface, features_ & NEXT);
    ui::set_text(play_.icon, ui::icon(playing_ ? PAUSE_ICON : PLAY_ICON));
    set_visible(seek_target_, duration_ > 0);
    if (elapsed_) {
      set_visible(elapsed_, duration_ > 0);
      set_visible(duration_label_, duration_ > 0);
      ui::set_text(duration_label_, time_label(duration_));
    }

    if (lyric_) {
      const auto lyrics = data["entities"]["lyrics"];
      const char *line_track = lyrics["attributes"]["track"] | "";
      const char *line = lyrics["state"] | "";
      const bool valid_line = has_track && *track && std::strcmp(track, line_track) == 0
                              && std::strcmp(line, "unknown") && std::strcmp(line, "unavailable");
      ui::set_text(lyric_, valid_line ? line : "");
    }
  }

  void on_picture(lv_obj_t *place, tessera::PictureState state) override {
    if (place == art_) set_visible(art_icon_, state != tessera::PictureState::SHOWN);
  }

  void on_tick(uint32_t epoch) override {
    if (duration_ <= 0) return;
    const float since = playing_ && updated_at_ && epoch >= updated_at_ ? epoch - updated_at_ : 0;
    const float seconds = std::min(duration_, position_ + since);
    const int width = static_cast<int>(seek_box_.w * seconds / duration_);
    if (width != fill_width_) {
      fill_width_ = width;
      set_visible(fill_, width > 0);
      lv_obj_set_width(fill_, std::max(1, width));
    }
    if (elapsed_) ui::set_text(elapsed_, time_label(seconds));
  }

  void on_tap() override {
    if (entity_.empty()) return;
    const auto point = tessera::tap_point();
    if (play_.box.contains(point.x, point.y) && (features_ & (playing_ ? PAUSE : PLAY))) {
      tessera::wish(entity_.c_str(), tessera::Wish::PLAYING, playing_ ? "0" : "1");
    } else if (previous_.box.contains(point.x, point.y) && (features_ & PREVIOUS)) {
      tessera::action("media_player.media_previous_track", entity_.c_str());
    } else if (next_.box.contains(point.x, point.y) && (features_ & NEXT)) {
      tessera::action("media_player.media_next_track", entity_.c_str());
    } else if (seekable_ && seek_box_.contains(point.x, point.y)) {
      JsonDocument fields;
      const float fraction = static_cast<float>(point.x - seek_box_.x) / std::max(1, seek_box_.w - 1);
      fields["seek_position"] = std::lround(duration_ * fraction);
      tessera::action("media_player.media_seek", entity_.c_str(), fields.as<JsonObjectConst>());
    }
  }

  void on_theme() override {
    paint_background();
    if (status_) ui::set_color(status_, theme::INSTRUMENT_GLOW);
    if (lyric_) ui::set_color(lyric_, theme::INSTRUMENT_GLOW);
    for (auto *text : {title_, artist_, elapsed_, duration_label_, art_icon_}) {
      if (text) ui::set_color(text, theme::INSTRUMENT_INK);
    }
    ui::set_fill(track_, tessera::Tone::NORMAL, theme::INSTRUMENT_MUTED);
    ui::set_fill(fill_, tessera::Tone::NORMAL, theme::INSTRUMENT_GLOW);
    if (art_back_) ui::set_fill(art_back_, tessera::Tone::NORMAL, theme::INSTRUMENT_LINE);
    for (auto *key : {&previous_, &play_, &next_}) {
      const bool primary = key == &play_;
      ui::set_fill(key->surface, tessera::Tone::NORMAL, primary ? theme::INSTRUMENT_GLOW : theme::INSTRUMENT_LINE);
      ui::set_color(key->icon, primary ? theme::INSTRUMENT : theme::INSTRUMENT_INK);
    }
  }

 private:
  void paint_background() {
    ui::set_card_color(CardColor::INSTRUMENT);
    const auto base = ui::color(theme::INSTRUMENT);
    lv_obj_set_style_bg_color(background_, lv_color_mix(ui::color(PALETTES[palette_][0]), base, 98), 0);
    lv_obj_set_style_bg_grad_color(background_, lv_color_mix(ui::color(PALETTES[palette_][1]), base, 49), 0);
  }

  void create_art(lv_obj_t *parent, const Box &area) {
    art_back_ = ui::block(parent, theme::INSTRUMENT_LINE);
    area.place(art_back_);
    lv_obj_set_style_clip_corner(art_back_, true, 0);
    art_icon_ = label(art_back_, Font::ICON, theme::INSTRUMENT_INK, 0,
                      (area.h - ui::line_height(Font::ICON)) / 2, area.w, LV_TEXT_ALIGN_CENTER);
    ui::set_text(art_icon_, ui::icon(MUSIC_ICON));
    if (ui::pictures()) {
      art_ = ui::picture(art_back_, tessera::Placeholder::NONE);
      Box{0, 0, area.w, area.h}.place(art_);
    }
  }

  void create_key(Key &key, const Box &area, uint32_t glyph, Font font, bool primary) {
    key.box = area;
    key.surface = ui::block(background_, primary ? theme::INSTRUMENT_GLOW : theme::INSTRUMENT_LINE);
    area.place(key.surface);
    lv_obj_set_style_radius(key.surface, LV_RADIUS_CIRCLE, 0);
    key.icon = label(key.surface, font, primary ? theme::INSTRUMENT : theme::INSTRUMENT_INK,
                     0, (area.h - ui::line_height(font)) / 2, area.w, LV_TEXT_ALIGN_CENTER);
    ui::set_text(key.icon, ui::icon(glyph));
    ui::takes_taps(key.surface);
  }

  const tessera::Plugin *plugin_;
  tessera::Text entity_;
  unsigned palette_ = 0;
  bool playing_ = false, seekable_ = false;
  uint32_t features_ = 0, updated_at_ = 0;
  float duration_ = 0, position_ = 0;
  int fill_width_ = -1;
  Box seek_box_;
  Key previous_, play_, next_;
  lv_obj_t *background_{}, *art_{}, *art_back_{}, *art_icon_{};
  lv_obj_t *status_{}, *title_{}, *artist_{}, *lyric_{};
  lv_obj_t *seek_target_{}, *track_{}, *fill_{}, *elapsed_{}, *duration_label_{};
};

void SpotifyGlow::setup() {
  add_tile("player", [this]() { return new PlayerTile(this); });
}

}  // namespace esphome::spotify_glow
