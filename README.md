# Spotify Lyrics

A Tessera music tile with album artwork, an soft cover-colored gradient that fills the player from the center to the corners, a seek bar and playback controls. The full-screen player's three-line menu icon opens the categories supported by your Home Assistant Spotify integration, including recently played tracks, playlists, artists, albums and liked songs. It uses the media player you already have in Home Assistant.

## Set up

1. Unzip the download and copy the whole `spotify_glow` folder into `/config/tessera-plugins/` on your Home Assistant machine. The manifest should be at `/config/tessera-plugins/spotify_glow/tessera-plugin.yaml`.
2. Open **Plugins** in Tessera, find **Spotify Lyrics**, select the screen and install the plugin. Tessera builds and updates the screen firmware.
3. In the page editor, add **Spotify Lyrics** from **Plugins** and select your existing `media_player.spotify_…` entity in the tile inspector. Use **Whole page** for the largest cover and room for lyrics.

The tile uses Tessera Plugin API 0.31. Supported controls depend on what the player reports to Home Assistant. For the official integration, start Spotify on an available Spotify Connect device if the player is idle. Some boards do not display pictures.

## Open the player and lyrics

Tap the cover, title or another free area of the tile to open the full-screen player. Playback buttons and the seek bar still control playback directly. The microphone icon in the player's bottom-right corner opens the lyrics view. The tile also has a microphone button that opens it directly.

## Update an existing installation

Replace the existing `/config/tessera-plugins/spotify_glow/` folder with this version of the same folder. In the screen's **Plugins** tab open **Spotify Lyrics**, choose **Build again** (or install the offered update), and wait for the screen to return online. The existing tile and entity selections are reused.

Update the optional Home Assistant lyrics package as well to get the new fallback lookup and clearer statuses. Keep the existing sensor IDs, reapply your player entity in the new YAML and restart Home Assistant. The library uses the existing media player.

## Lyrics (optional)

1. Copy `home-assistant/spotify_glow_lyrics.yaml` to your Home Assistant packages directory. If you haven't enabled packages, follow the [Home Assistant packages guide](https://www.home-assistant.io/docs/configuration/packages/).
2. In your copy of the package, replace every occurrence of `media_player.spotify_your_account` with the entity you chose in Tessera. Check your Home Assistant configuration and restart it.
3. The tile defaults to `sensor.spotify_glow_lyric`. If Home Assistant gave it a different ID, select that sensor under **Lyrics sensor**. Set the tile to **Whole page**. When LRCLIB has synced lyrics, the tile shows the current line. When only plain lyrics are available, it shows the first line. The lyrics view tells you if you need to choose a sensor, if it is waiting, or if the provider found no lyrics.

If packages are new to your installation, create `/config/packages/` and add the following to `configuration.yaml`. If there is already a `homeassistant:` section, add only the indented `packages:` line to that section.

```yaml
homeassistant:
  packages: !include_dir_named packages
```

The lyrics package sends the title, artist, album and duration of the currently tracked song to [LRCLIB](https://lrclib.net/). It keeps the result in Home Assistant and sends just the current line to the tile. The core tile works with the Spotify integration's existing Home Assistant connection.

## Aktualizacja i używanie

Podmień pliki w folderze `/config/tessera-plugins/spotify_glow/`. W zakładce **Plugins** ekranu wybierz **Spotify Lyrics → Build again** albo zainstaluj dostępną aktualizację.

Dotknij okładki, tytułu lub tła kafelka, żeby otworzyć odtwarzacz na całym ekranie. Dotknij mikrofonu w prawym dolnym rogu. Mikrofon na kafelku otwiera tekst od razu. Jeżeli czujnik jest już ustawiony, zachowasz swój wybór. Podmień również pakiet tekstów w Home Assistancie i przywróć w nim identyfikator swojego odtwarzacza. W nowej wersji pakiet ma zapasowe wyszukiwanie tekstów. Ikona trzech kresek w lewym dolnym rogu prowadzi do ostatnio odtwarzanych utworów, playlist i pozostałych kategorii udostępnionych przez Spotify.

Jeśli ekran pokazuje „Czujnik tekstu niedostępny”, sprawdź w **Narzędzia deweloperskie → Stany**, czy istnieją `sensor.spotify_glow_lyric` i `sensor.spotify_glow_lyrics_cache`. Jeśli czujnik pamięci ma stan `retry`, jego atrybuty `exact_status` i `search_status` pokazują kod odpowiedzi. Kod `0` oznacza, że Home Assistant nie otrzymał odpowiedzi dla tego zapytania albo go pominął.

## Instalacja w skrócie

1. Rozpakuj ZIP. Skopiuj folder `spotify_glow` do `/config/tessera-plugins/` w Home Assistancie.
2. W Tessera otwórz **Plugins**, wybierz **Spotify Lyrics**, zaznacz ekran i zainstaluj wtyczkę.
3. W edytorze dodaj kafelek **Spotify Lyrics** i wybierz swoją encję `media_player.spotify_…`. Ustaw **Whole page**, żeby uzyskać dużą okładkę i miejsce na tekst.
4. Jeśli chcesz mieć tekst piosenki, wgraj plik `home-assistant/spotify_glow_lyrics.yaml` jako pakiet Home Assistanta. Podmień w nim `media_player.spotify_your_account` na swoją encję, sprawdź konfigurację i zrestartuj HA. W ustawieniach kafelka wybierz `sensor.spotify_glow_lyric`.

[Instrukcja Tessery](https://tessera-maxgramser.on-forge.com/docs/plugins) · [Spotify w Home Assistancie](https://www.home-assistant.io/integrations/spotify/)
