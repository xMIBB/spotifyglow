#pragma once

#include "esphome/components/smart_display/plugin_api.h"

namespace esphome::spotify_glow {

struct Palette {
  lv_color_t center;
  lv_color_t outer;
};

Palette fallback_palette(const char *track);
bool cover_palette(lv_obj_t *place, Palette &palette);
void fade_cover(lv_obj_t *place);
void transition_text(lv_obj_t *label, const char *text, bool verse = false);
void animate_progress(lv_obj_t *fill, int width, bool slide);

class Glow {
 public:
  ~Glow();
  void open(lv_obj_t *background, int width, int height);
  void set(Palette palette, bool animate = true);

 private:
  struct Surface;
  void render(int32_t amount);

  lv_obj_t *background_ = nullptr;
  lv_obj_t *image_ = nullptr;
  Surface *surface_ = nullptr;
  Palette from_{}, shown_{}, target_{};
  bool painted_ = false;
};

}  // namespace esphome::spotify_glow
