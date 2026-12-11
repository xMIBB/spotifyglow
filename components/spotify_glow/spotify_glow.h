#pragma once
#include "esphome/core/component.h"
#include "esphome/components/smart_display/plugin_api.h"

namespace esphome::spotify_glow {

class LibraryCard;

// The plugin: an ESPHome component and a tessera::Plugin. It registers its tile types in setup().
class SpotifyGlow : public Component, public tessera::Plugin {
 public:
  void setup() override;
  void on_message(JsonObjectConst message) override;
  void set_library(LibraryCard *card) { library_ = card; }
  void clear_library(LibraryCard *card);
  float get_setup_priority() const override { return setup_priority::DATA; }
 private:
  LibraryCard *library_ = nullptr;
};

}  // namespace esphome::spotify_glow
