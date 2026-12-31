# CATalog 🐈

<p align="center"><a href="https://ko-fi.com/studio87"><img src="https://raw.githubusercontent.com/SpeakingColors/.github/main/assets/kofi-banner.svg" alt="Support Studio 87 on Ko-fi" width="440"></a></p>

<img src="assets/catalog-logo.png" width="160" alt="logo">

Sample manager for your studio (standalone and VST3): scan your sample folders, search, tag, rate, favourite, and listen.

Two plugins, one library:
- **CATalog** is an instrument for its own track: the keys of your keyboard play the selected sample.
- **CATalog FX** is an effect for any track or the master: your sound goes through untouched and the preview is added on top.

**Manual:** [PDF, opens in the browser](https://github.com/SpeakingColors/CATalog/blob/main/docs/CATalog-manual.pdf)

<p align="center"><img src="docs/screenshot.png" alt="CATalog sample manager" width="900"><br><sub>Screenshot of the real plugin window (Linux standalone build) with a small test library.</sub></p>

## Status
Early. What exists today:
- A tested pure C++ library model (`src/core`): import as many folders as you like (every subfolder at any depth is read), formats wav, aiff, flac, ogg, mp3, m4a, aac, opus and more (what plays depends on the decoders in your OS and JUCE), BPM and key from file names and from the audio itself (`Analysis.h`: onset curve for tempo, chroma profile for key, plain wav read directly; other formats are decoded by the app), type (kick, snare, hat, bass, synth, stab, pad, lead, vocal, fx, loop...) from file and folder words first and from the sound when the name says nothing, genre only from words in names, stem files found next to a loop (`Loop_drums`, `Loop_bass`, a `Loop stems` folder), watch-folder rescan, natural sort, search by words, tags, folder, type, genre, key, favourites, rating, BPM range, and your tags / favourites / ratings / type fixes kept in a plain text file that survives rescans. These are estimates, not certainties.
- A JUCE app and plugin shell (`src/catalog`) with a real cat-ui window (wood cheeks, resizable at a fixed aspect, three tabs). Library: folder tree, tag list, type chips, search with genre, key and sort filters, the sample table with favourite stars, and a preview panel with waveform, spectrum, play, loop, auto-play, pitch, volume, tempo sync, level meter, type fix, tag chips, star rating and drag to the DAW. Stems: the stem files found next to the selected loop, click a card to play it (CATalog does not split audio into stems). Splice: opens Splice in a window of its own and brings the sounds you download into the folder you chose (Splice does not allow other apps to show its site inside them). Four colour looks in Settings.
- Loading the plugin never reads your sample folders: that happens in the background when you open the window, and what the analysis heard is remembered. The preview plays from memory, never from the disk on the audio thread.
- Pitch and tempo sync work like tape: speed and pitch move together (no separate time stretch here; Stretch Cat does that). The sync tempo follows the host tempo when used as a plugin until you turn the knob.
- Not built: send to SupurrSaw (needs the shared single-cycle wave library on the SupurrSaw side), saved searches (the preset bar in the mockup), Add files, the Doubles and Missing samples tabs (designed in the mockup). Tried with a generated library of one million files; the m4a and aac paths depend on the OS decoder.

Run the model tests: `sh tests/run.sh` (needs only g++). The plugins without a DAW: `cmake --build build --target CATalog_test CATalogFX_test`, run with an empty HOME.

<p align="center">
  <a href="https://ko-fi.com/studio87"><img src="https://img.shields.io/badge/Support_Studio_87-on_Ko--fi-FF5E5B?style=for-the-badge&logo=kofi&logoColor=white" alt="Support Studio 87 on Ko-fi"></a>
</p>

☕ Free and open source, made by one person. If it helps your music, a coffee on [Ko-fi](https://ko-fi.com/studio87) keeps it coming. 💜

## Docs
- [Interactive mockups](docs/README.md)
- [Roadmap](ROADMAP.md)

## License
AGPL-3.0-or-later, see [LICENSE](LICENSE).

Not affiliated with or endorsed by any hardware maker named here. All trademarks belong to their owners.
