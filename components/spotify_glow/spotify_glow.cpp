#include "spotify_glow.h"
#include "appearance.h"
#include "library.h"

#include "esphome/core/hal.h"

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
constexpr uint32_t PREVIOUS_ICON = 0xF04AE, NEXT_ICON = 0xF04AD, LYRICS_ICON = 0xF036C;
constexpr const char *PLAYER_CARD = "now_playing";
constexpr const char *LYRICS_CARD = "lyrics", *TILE_LYRICS_CARD = "tile_lyrics";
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

Key text_key(lv_obj_t *parent, const Box &area, const char *text, Font font = Font::BODY) {
  auto *surface = ui::block(parent, theme::INSTRUMENT_LINE);
  area.place(surface);
  auto *caption = label(surface, font, theme::INSTRUMENT_INK, 0,
                        (area.h - ui::line_height(font)) / 2, area.w, LV_TEXT_ALIGN_CENTER);
  ui::set_text(caption, text);
  ui::takes_taps(surface);
  return {area, surface, caption};
}

void paint_key(const Key &key) {
  ui::set_fill(key.surface, tessera::Tone::NORMAL, theme::INSTRUMENT_LINE);
  ui::set_color(key.icon, theme::INSTRUMENT_INK);
}

void set_visible(lv_obj_t *object, bool visible) {
  if (visible) lv_obj_remove_flag(object, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(object, LV_OBJ_FLAG_HIDDEN);
}

bool usable_lyric(const char *line) {
  return *line && std::strcmp(line, "unknown") && std::strcmp(line, "unavailable");
}

bool same_lyric_track(JsonObjectConst data) {
  const auto attrs = data["attributes"], lyric = data["entities"]["lyrics"]["attributes"];
  const char *track = attrs["media_content_id"] | "", *lyric_track = lyric["track"] | "";
  if (*track && *lyric_track) return std::strcmp(track, lyric_track) == 0;
  const char *title = attrs["media_title"] | "", *artist = attrs["media_artist"] | "";
  return *title && *artist && !std::strcmp(title, lyric["title"] | "") && !std::strcmp(artist, lyric["artist"] | "");
}

std::string time_label(float seconds) {
  const int whole = static_cast<int>(seconds);
  char timestamp[20];
  std::snprintf(timestamp, sizeof(timestamp), "%d:%02d", whole / 60, whole % 60);
  return timestamp;
}
}  // namespace

class Artwork {
 public:
  void open(lv_obj_t *parent, const Box &area, const char *entity) {
    entity_ = entity;
    frame_ = ui::block(parent, theme::INSTRUMENT_LINE);
    area.place(frame_);
    lv_obj_set_style_clip_corner(frame_, true, 0);
    const Font icon_font = area.w < ui::mm(10) ? Font::ICON_SMALL : Font::ICON;
    symbol_ = label(frame_, icon_font, theme::INSTRUMENT_INK, 0,
                    (area.h - ui::line_height(icon_font)) / 2, area.w, LV_TEXT_ALIGN_CENTER);
    ui::set_text(symbol_, ui::icon(MUSIC_ICON));
    if (ui::pictures()) {
      place_ = ui::picture(frame_, tessera::Placeholder::NONE);
      Box{0, 0, area.w, area.h}.place(place_);
    }
  }

  void on_track(const char *track, Glow &glow) {
    if (track_ == track && have_palette_) return;
    if (track_ != track) {
      const bool previous = !track_.empty();
      track_ = track;
      have_palette_ = false;
      if (place_ && previous) {
        // Leave the cover empty through a picture round so Tessera releases the previous cached cover.
        clearing_ = true;
        cleared_at_ = esphome::millis();
        ui::set_picture(place_, "");
        set_visible(symbol_, true);
      }
      if (place_ && *track && !clearing_) request();
    }
    // Keep the last real artwork's palette while the next cover is on its way.
    if (!place_ || !*track || !ever_had_palette_) glow.set(fallback_palette(track));
  }

  void on_theme(Glow &glow) {
    if (frame_) {
      ui::set_fill(frame_, tessera::Tone::NORMAL, theme::INSTRUMENT_LINE);
      ui::set_color(symbol_, theme::INSTRUMENT_INK);
    }
    glow.set(ever_had_palette_ && !track_.empty() ? palette_ : fallback_palette(track_.c_str()), false);
  }

  void on_tick() {
    if (!clearing_ || esphome::millis() - cleared_at_ < 1500u) return;
    clearing_ = false;
    if (!track_.empty()) request();
  }

  void on_picture(lv_obj_t *place, tessera::PictureState state, Glow &glow) {
    if (place != place_ || track_.empty() || clearing_) return;
    const bool shown = state == tessera::PictureState::SHOWN;
    set_visible(symbol_, !shown);
    if (!shown) {
      glow.set(fallback_palette(track_.c_str()));
      ever_had_palette_ = false;
      return;
    }
    fade_cover(place);
    if (cover_palette(place, palette_)) {
      have_palette_ = ever_had_palette_ = true;
      glow.set(palette_);
    }
  }

 private:
  void request() {
    if (!entity_.empty()) ui::set_picture(place_, "cover:" + std::string(entity_.c_str()), tessera::Fit::COVER);
  }

  lv_obj_t *frame_{}, *symbol_{}, *place_{};
  tessera::Text entity_, track_;
  Palette palette_{};
  uint32_t cleared_at_ = 0;
  bool clearing_ = false, have_palette_ = false, ever_had_palette_ = false;
};

class PlayerView {
 public:
  explicit PlayerView(const tessera::Plugin *plugin) : plugin_(plugin) {}

  void create(lv_obj_t *parent, int width, int height, const char *entity, int tile, bool full,
              bool expanded, bool lyric_preview) {
    entity_ = entity;
    tile_ = tile;
    expanded_ = expanded;
    const bool compact = height < ui::px(200);
    const int margin = ui::px(compact ? 6 : 12);
    const int gap = ui::px(compact ? 3 : 8);
    const int body_h = ui::line_height(Font::BODY);
    const int key_size = ui::mm(compact ? 7 : 8);
    const int seek_height = compact ? ui::px(14) : ui::mm(7);
    const int inner_w = width - margin * 2;
    const int footer = expanded ? key_size + gap : 0;
    const int content_h = height - footer;
    const int inner_h = content_h - margin * 2;
    const bool wide = inner_w * 100 >= inner_h * (full ? 96 : 130);
    const Font title_font = compact ? Font::BODY : full ? Font::HEADLINE : Font::TITLE;
    const Font icon_font = compact ? Font::ICON_SMALL : Font::ICON;
    const int title_h = ui::line_height(title_font);
    const int heading_h = compact ? 0 : body_h + gap / 2;
    const int time_h = compact ? 0 : body_h;
    const int controls_h = heading_h + title_h + body_h + gap * 2 + seek_height + time_h + key_size;
    const bool show_lyrics = lyric_preview && !compact && inner_h >= controls_h + body_h * 2 + gap * 2;
    const int lyric_h = show_lyrics ? body_h * 2 + gap : 0;
    const int player_h = controls_h + lyric_h;
    const int min_controls_w = key_size * (expanded ? 3 : 4) + gap * 4;
    const int max_wide_art = std::min(inner_w * 43 / 100, inner_w - min_controls_w);
    const int available_art = wide ? std::min(inner_h, max_wide_art) : inner_h - player_h - gap;
    const int art_size = std::min(inner_w, std::max(0, available_art));
    const bool show_art = art_size >= ui::mm(8);
    const int art_x = wide ? margin : (width - art_size) / 2;
    const int art_y = wide ? (content_h - art_size) / 2 : margin;
    const int player_x = wide && show_art ? art_x + art_size + gap * 2 : margin;
    const int player_w = width - margin - player_x;
    const int player_y = wide || !show_art ? std::max(margin, (content_h - player_h) / 2) : art_y + art_size + gap;
    const auto align = wide ? LV_TEXT_ALIGN_LEFT : LV_TEXT_ALIGN_CENTER;

    background_ = ui::block(parent, theme::INSTRUMENT);
    Box{0, 0, width, height}.place(background_);
    glow_.open(background_, width, height);
    if (show_art) artwork_.open(background_, {art_x, art_y, art_size, art_size}, entity);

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
    const int controls_w = expanded ? player_w : player_w - key_size - gap;
    const int spacing = std::min(key_size + gap, (controls_w - key_size) / 2);
    const int key_x = player_x + (controls_w - key_size) / 2;
    create_key(previous_, {key_x - spacing, key_y, key_size, key_size}, PREVIOUS_ICON, icon_font, false);
    create_key(play_, {key_x, key_y, key_size, key_size}, PLAY_ICON, icon_font, true);
    create_key(next_, {key_x + spacing, key_y, key_size, key_size}, NEXT_ICON, icon_font, false);

    if (expanded) {
      const auto *caption = plugin_->text("lyrics_button");
      const int button_w = std::max(key_size, ui::text_width(caption, Font::BODY) + 2 * gap);
      lyrics_key_ = text_key(background_, {width - margin - button_w, height - margin - key_size, button_w, key_size},
                             caption);
      const auto *library = plugin_->text("library");
      const int library_w = std::min(inner_w - button_w - gap, ui::text_width(library, Font::BODY) + 2 * gap);
      library_key_ = text_key(background_, {margin, height - margin - key_size, library_w, key_size}, library);
    } else {
      lyrics_key_ = text_key(background_, {width - margin - key_size, height - margin - key_size, key_size, key_size},
                             ui::icon(LYRICS_ICON).c_str(), icon_font);
    }

    if (show_lyrics) {
      lyric_ = ui::text(background_, Font::BODY, theme::INSTRUMENT_GLOW);
      Box{player_x, key_y + key_size + gap, controls_w, body_h * 2}.place(lyric_);
      lv_obj_set_style_text_align(lyric_, LV_TEXT_ALIGN_CENTER, 0);
    }
    on_theme();
  }

  void on_state(JsonObjectConst data) {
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

    const char *artist = attrs["media_artist"] | "";
    const std::string artwork_track = !has_track ? "" : *track ? track : std::string(title) + '\n' + artist;
    artwork_.on_track(artwork_track.c_str(), glow_);
    const char *status = playing_ ? "playing" : paused ? "paused" : "buffering";
    if (status_) transition_text(status_, has_track ? plugin_->text(status) : "");
    transition_text(title_, has_track ? title : plugin_->text(!*state ? "choose" : !connected ? "offline" : "idle"));
    transition_text(artist_, has_track ? artist : connected ? plugin_->text("start") : "");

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
      const char *line = lyrics["state"] | "";
      transition_text(lyric_, has_track && same_lyric_track(data) && usable_lyric(line) ? line : "", true);
    }
  }

  void on_picture(lv_obj_t *place, tessera::PictureState state) {
    artwork_.on_picture(place, state, glow_);
  }

  void on_tick(uint32_t epoch) {
    artwork_.on_tick();
    if (duration_ <= 0) return;
    const float since = playing_ && updated_at_ && epoch >= updated_at_ ? epoch - updated_at_ : 0;
    const float seconds = std::min(duration_, position_ + since);
    const int width = static_cast<int>(seek_box_.w * seconds / duration_);
    if (width != fill_width_) {
      const bool smooth = fill_width_ > 0 && width > fill_width_ && width - fill_width_ < seek_box_.w / 8;
      fill_width_ = width;
      set_visible(fill_, width > 0);
      animate_progress(fill_, std::max(1, width), smooth);
    }
    if (elapsed_) ui::set_text(elapsed_, time_label(seconds));
  }

  void on_tap() {
    const auto point = tessera::tap_point();
    if (lyrics_key_.box.contains(point.x, point.y)) {
      open_card(expanded_ ? LYRICS_CARD : TILE_LYRICS_CARD);
    } else if (expanded_ && library_key_.box.contains(point.x, point.y)) {
      tessera::open_card(plugin_->plugin_id(), "library", entity_.c_str(), tile_, plugin_->text("library"));
    } else if (play_.box.contains(point.x, point.y) && (features_ & (playing_ ? PAUSE : PLAY))) {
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
    } else if (!expanded_) {
      open_card(PLAYER_CARD);
    }
  }

  void on_theme() {
    if (!expanded_) ui::set_card_color(CardColor::INSTRUMENT);
    artwork_.on_theme(glow_);
    paint_key(lyrics_key_);
    if (expanded_) paint_key(library_key_);
    if (status_) ui::set_color(status_, theme::INSTRUMENT_GLOW);
    if (lyric_) ui::set_color(lyric_, theme::INSTRUMENT_GLOW);
    for (auto *text : {title_, artist_, elapsed_, duration_label_}) {
      if (text) ui::set_color(text, theme::INSTRUMENT_INK);
    }
    ui::set_fill(track_, tessera::Tone::NORMAL, theme::INSTRUMENT_MUTED);
    ui::set_fill(fill_, tessera::Tone::NORMAL, theme::INSTRUMENT_GLOW);
    for (auto *key : {&previous_, &play_, &next_}) {
      const bool primary = key == &play_;
      ui::set_fill(key->surface, tessera::Tone::NORMAL, primary ? theme::INSTRUMENT_GLOW : theme::INSTRUMENT_LINE);
      ui::set_color(key->icon, primary ? theme::INSTRUMENT : theme::INSTRUMENT_INK);
    }
  }

 private:
  void open_card(const char *id) {
    tessera::open_card(plugin_->plugin_id(), id, entity_.c_str(), tile_, plugin_->text("player_title"));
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
  int tile_ = -1;
  Glow glow_;
  Artwork artwork_;
  bool playing_ = false, seekable_ = false, expanded_ = false;
  uint32_t features_ = 0, updated_at_ = 0;
  float duration_ = 0, position_ = 0;
  int fill_width_ = -1;
  Box seek_box_;
  Key previous_, play_, next_, lyrics_key_, library_key_;
  lv_obj_t *background_{};
  lv_obj_t *status_{}, *title_{}, *artist_{}, *lyric_{};
  lv_obj_t *seek_target_{}, *track_{}, *fill_{}, *elapsed_{}, *duration_label_{};
};

class PlayerTile : public tessera::Tile {
 public:
  explicit PlayerTile(const tessera::Plugin *plugin) : view_(plugin) {}
  void create(const tessera::TileContext &c) override {
    view_.create(c.parent, c.width, c.height, c.entity, c.tile, c.full, false, (c.options["lyrics"] | "")[0] != '\0');
  }
  void on_state(JsonObjectConst data) override { view_.on_state(data); }
  void on_theme() override { view_.on_theme(); }
  void on_tick(uint32_t epoch) override { view_.on_tick(epoch); }
  void on_tap() override { view_.on_tap(); }
  void on_picture(lv_obj_t *place, tessera::PictureState state) override { view_.on_picture(place, state); }

 private:
  PlayerView view_;
};

class PlayerCard : public tessera::Card {
 public:
  explicit PlayerCard(const tessera::Plugin *plugin) : view_(plugin) {}
  void open(const tessera::CardContext &c) override {
    view_.create(c.parent, c.width, c.height, c.entity, c.tile, true, true, true);
  }
  void on_state(JsonObjectConst data) override { view_.on_state(data); }
  void on_theme() override { view_.on_theme(); }
  void on_tick(uint32_t epoch) override { view_.on_tick(epoch); }
  void on_tap() override { view_.on_tap(); }
  void on_picture(lv_obj_t *place, tessera::PictureState state) override { view_.on_picture(place, state); }

 private:
  PlayerView view_;
};

class LyricsCard : public tessera::Card {
 public:
  LyricsCard(const tessera::Plugin *plugin, bool from_player) : plugin_(plugin), from_player_(from_player) {}

  void open(const tessera::CardContext &c) override {
    entity_ = c.entity;
    tile_ = c.tile;
    background_ = ui::block(c.parent, theme::INSTRUMENT);
    Box{0, 0, c.width, c.height}.place(background_);
    glow_.open(background_, c.width, c.height);
    const int margin = ui::px(12), gap = ui::px(9);
    const int width = c.width - margin * 2, key_h = ui::mm(8);
    const int title_h = ui::line_height(Font::TITLE), body_h = ui::line_height(Font::BODY);
    const int thumbnail = title_h + body_h;
    artwork_.open(background_, {margin, margin, thumbnail, thumbnail}, c.entity);
    const int metadata_x = margin + thumbnail + gap;
    const int metadata_w = c.width - margin - metadata_x;
    title_ = label(background_, Font::TITLE, theme::INSTRUMENT_INK, metadata_x, margin, metadata_w);
    ui::marquee(title_);
    artist_ = label(background_, Font::BODY, theme::INSTRUMENT_MUTED, metadata_x, margin + title_h, metadata_w);
    const auto *caption = plugin_->text("player_button");
    const int button_w = std::max(key_h, ui::text_width(caption, Font::BODY) + 2 * gap);
    player_key_ = text_key(background_, {c.width - margin - button_w, c.height - margin - key_h, button_w, key_h},
                           caption);

    const int area_y = margin + title_h + body_h + gap;
    const int area_h = c.height - margin - key_h - gap - area_y;
    const Font lyric_font = area_h >= ui::px(160) ? Font::HEADLINE : Font::BODY_LARGE;
    const int line_h = ui::line_height(lyric_font);
    const bool surroundings = area_h >= line_h * 2 + (body_h + gap) * 2;
    const int active_h = std::min(line_h * 2, std::max(line_h, area_h));
    const int active_y = area_y + std::max(0, (area_h - active_h) / 2);
    line_ = lyric_label({margin, active_y, width, active_h}, lyric_font, theme::INSTRUMENT_GLOW);
    if (surroundings) {
      previous_ = lyric_label({margin, active_y - gap - body_h, width, body_h}, Font::BODY, theme::INSTRUMENT_MUTED);
      next_ = lyric_label({margin, active_y + active_h + gap, width, body_h}, Font::BODY, theme::INSTRUMENT_MUTED);
    }
    on_theme();
  }

  void on_state(JsonObjectConst data) override {
    const auto attrs = data["attributes"];
    const auto lyrics = data["entities"]["lyrics"].as<JsonObjectConst>();
    const char *title = attrs["media_title"] | "";
    const char *state = data["state"] | "";
    const char *track = attrs["media_content_id"] | "";
    const char *line = lyrics["state"] | "";
    const char *status = lyrics["attributes"]["lookup"] | "";
    const bool active = !std::strcmp(state, "playing") || !std::strcmp(state, "paused");
    const bool matching = active && same_lyric_track(data);
    const char *artist = attrs["media_artist"] | "", *coming = lyrics["attributes"]["next"] | "";
    const std::string artwork_track = !active ? "" : *track ? track : std::string(title) + '\n' + artist;
    artwork_.on_track(artwork_track.c_str(), glow_);
    transition_text(title_, active && *title ? title : plugin_->text("lyrics_button"));
    transition_text(artist_, active ? artist : "");
    const char *message = nullptr;
    if (lyrics.isNull()) message = "lyrics_choose";
    else if (!active) message = "start";
    else if (!std::strcmp(status, "metadata")) message = "lyrics_metadata";
    else if (!std::strcmp(status, "missing")) message = "lyrics_missing";
    else if (!std::strcmp(status, "retry")) message = "lyrics_retry";
    else if (!std::strcmp(line, "unavailable") || (!*status && !std::strcmp(line, "unknown")))
      message = "lyrics_offline";
    else if (!matching) message = !std::strcmp(status, "ready") ? "lyrics_mismatch" : "lyrics_waiting";
    else if (!usable_lyric(line)) message = *coming ? "lyrics_intro" : "lyrics_waiting";

    transition_text(line_, message ? plugin_->text(message) : line, true);
    if (previous_) transition_text(previous_, matching && !message ? (lyrics["attributes"]["previous"] | "") : "");
    if (next_) transition_text(next_, matching ? coming : "");
  }

  void on_theme() override {
    artwork_.on_theme(glow_);
    paint_key(player_key_);
    ui::set_color(title_, theme::INSTRUMENT_INK);
    ui::set_color(artist_, theme::INSTRUMENT_MUTED);
    ui::set_color(line_, theme::INSTRUMENT_GLOW);
    if (previous_) ui::set_color(previous_, theme::INSTRUMENT_MUTED);
    if (next_) ui::set_color(next_, theme::INSTRUMENT_MUTED);
  }

  void on_tap() override {
    const auto point = tessera::tap_point();
    if (player_key_.box.contains(point.x, point.y)) open_player();
  }

  void on_tick(uint32_t) override { artwork_.on_tick(); }
  void on_picture(lv_obj_t *place, tessera::PictureState state) override { artwork_.on_picture(place, state, glow_); }

  bool on_back() override {
    if (!from_player_) return false;
    return open_player();
  }

 private:
  lv_obj_t *lyric_label(const Box &box, Font font, theme::Role role) {
    auto *object = ui::text(background_, font, role);
    box.place(object);
    lv_obj_set_style_text_align(object, LV_TEXT_ALIGN_CENTER, 0);
    return object;
  }

  bool open_player() {
    return tessera::open_card(plugin_->plugin_id(), PLAYER_CARD, entity_.c_str(), tile_, plugin_->text("player_title"));
  }

  const tessera::Plugin *plugin_;
  bool from_player_;
  tessera::Text entity_;
  int tile_ = -1;
  Glow glow_;
  Artwork artwork_;
  Key player_key_;
  lv_obj_t *background_{}, *title_{}, *artist_{}, *line_{}, *previous_{}, *next_{};
};

void SpotifyGlow::setup() {
  add_tile("player", [this]() { return new PlayerTile(this); });
  add_card("now_playing", [this]() { return new PlayerCard(this); });
  add_card("lyrics", [this]() { return new LyricsCard(this, true); });
  add_card("tile_lyrics", [this]() { return new LyricsCard(this, false); });
  add_card("library", [this]() { return new LibraryCard(this); });
}

void SpotifyGlow::on_message(JsonObjectConst message) {
  if (library_) library_->on_reply(message);
}

void SpotifyGlow::clear_library(LibraryCard *card) {
  if (library_ == card) library_ = nullptr;
}

}  // namespace esphome::spotify_glow
