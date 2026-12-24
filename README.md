<p align="center">
  <img src="experiments/native-metal/branding/menu-logo.png" alt="Corsairs: City of Abandoned Ships — Reconstruction" width="720">
</p>

<h1 align="center">Corsairs Remaster</h1>

<p align="center">Sail, fight and trade in City of Abandoned Ships, running natively on Apple Silicon through Metal.</p>

<p align="center">
  <a href="#build-from-source">Build from source</a> ·
  <a href="#downloads">Downloads</a> ·
  <a href="CHANGELOG.md">Changelog</a> ·
  <a href="#attribution">Attribution</a> ·
  <a href="#russian">Русский</a>
</p>

<p align="center">
  <img alt="macOS 15 or newer" src="https://img.shields.io/badge/macOS-15%2B-333333">
  <img alt="Apple Silicon" src="https://img.shields.io/badge/Apple%20Silicon-arm64-333333">
</p>

A native Mac version of GPK 1.3.2 AT + ReConstruction 1.4.1, with a Metal renderer, gameplay patches and a self-contained app. The engine, Python and runtime libraries are bundled; playing does not require Wine, CrossOver, Xcode or Homebrew.

<p align="center">
  <a href="docs/images/main-menu.webp"><img src="docs/images/main-menu.webp" alt="Corsairs main menu inside the ship’s cabin" width="1040"></a>
</p>

*Main menu of the current version. The game interface is Russian.*

Requires Apple Silicon and macOS 15 or newer. This fork has no ready-made app yet: it is built from source on top of the original project's app. Saves and settings live separately in `~/Library/Application Support/Iddictive Corsairs`; replacing the app preserves your progress.

## Features

- Native Metal rendering, lighting and shadows, weather-driven sea and sky.
- FXAA, texture delivery corrections and GPU skinning.
- Walking on your ship’s deck, with ship motion and deck contact.
- Crime, reputation, surrender and custody changes.
- Shared squad supplies and cabin officer equipment adapters.
- Progression balancing and per-hit firearm damage limits.
- Large nation flags and readable names on the world map, a land mini-map.
- Consistent trade-journal units, a revised main menu and external player state.

<p align="center">
  <a href="docs/images/on-deck.webp"><img src="docs/images/on-deck.webp" alt="Captain and crew on the moving ship’s deck" width="1040"></a>
</p>

*English promotional edit of the player’s deck capture.*

## Downloads

| Package | Use it for | Where to get it |
| --- | --- | --- |
| Source of this fork | Engine, renderer, scripts and tools | [This repository](https://github.com/veloxico/Corsairs-Remaster) |
| Original project's macOS app | Game data for local staging | [Original repository](https://github.com/iddictive/Corsairs-Remaster) |
| Pinned build inputs | Dependency headers, tools and reviewed originals | [Original project's release](https://github.com/iddictive/Corsairs-Remaster/releases/tag/experimental-metal) |

## Build from source

Requires Apple Silicon, macOS 15+, Xcode command-line tools and Python 3.10+. Install the original project's app first and rename it to `/Applications/Corsairs Remaster.app`: it supplies game assets for local development staging.

```sh
git clone --branch release --recurse-submodules https://github.com/veloxico/Corsairs-Remaster.git
cd Corsairs-Remaster
curl -fL -o build-inputs.tar.gz \
  https://github.com/iddictive/Corsairs-Remaster/releases/download/experimental-metal/Corsairs-Metal-build-inputs.tar.gz
tar -xzf build-inputs.tar.gz -C experiments/native-metal
python3 tools/prepare_metal_inputs.py --check
experiments/native-metal/run.sh --stage-only
experiments/native-metal/run.sh --launch-installed
```

For an already staged engine, `experiments/native-metal/install-engine.sh`
checks whether the game is closed. Add `--wait 60` to install when it exits
within the next minute. The installer leaves the running game alone.
For gameplay-only changes, `python3 tools/sync_metal_gameplay.py apply` waits
up to a minute for the game to close and verifies delivery. Use `--wait 0` to
return immediately if the game is open.

Engine sources are directly editable under `experiments/native-metal/engine`;
ordinary builds compile them without unpacking an archive or applying patches.
The input archive supplies dependency headers, tools and reviewed originals.
Its SHA-256 is `da54154935a894e84ca3a9d95248a2586605c5f417ec5965a1b3490cb5439a89`.
Its historical engine archive is unused. FFmpeg with H.264/AAC support is needed
once to prepare the original WMV cutscenes; verified prepared movies are reused.

Development staging has separate saves and never imports or overwrites the installed app’s saves. [Development instructions](docs/DEVELOPMENT.md) explain the owners, staging and packaging commands.

## Requirements and current status

- Apple Silicon Mac and macOS 15 or newer; Intel Macs are unsupported.
- Game interface: Russian.
- Experimental build: the player has reached the menu, sea, deck and prison scenes; wider gameplay and testing on other Macs remain open.
- App and nested dependencies are ad-hoc signed; the package is not notarized.

Restart after a resolution change if borders or incomplete interface graphics appear. The original unsigned package stalled during CoreAudio/TCC startup; the native launcher and complete bundle signature corrected the observed packaging defect in the subsequent player replay.

## Attribution

Based on [Corsairs Remaster](https://github.com/iddictive/Corsairs-Remaster) by Mikhail Drozdov (iddictive).
Missile flight & trajectory module: [Apogee](https://github.com/iddictive/Apogee). Explosion VFX & blast wave module: [Shockwave](https://github.com/iddictive/Shockwave). Both are under Apache 2.0.

`experiments/native-metal` is the supported runtime. `experiments/native-storm` retains source adapters required by the build; its old runtime is unsupported. The engine's original GPLv3 license is retained in `experiments/native-metal/engine/LICENSE.txt`; dependency notices accompany the build inputs. This repository does not grant ownership of third-party game content.

This is an unofficial, non-commercial fan project, not affiliated with the rights holders of the original game. All authors, licences and sources, and how to report a rights problem: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

---

<a id="russian"></a>

## Русский

«Корсары: Город потерянных кораблей» для Apple Silicon с нативным Metal-рендерером, на базе ГПК 1.3.2 AT + ReConstruction 1.4.1. В приложении уже есть движок, Python и необходимые библиотеки: для игры не нужны Wine, CrossOver, Xcode или Homebrew.

### Установка

Готового приложения у этого форка пока нет, игра собирается из исходников: см. [Build from source](#build-from-source). Нужны Apple Silicon и macOS 15 или новее. Сохранения и настройки хранятся отдельно от приложения и переживают его замену.

### Что изменено

Нативный рендерер, свет, тени, море и небо, сглаживание FXAA, загрузка текстур и GPU skinning; прогулки по палубе, преступления и репутация, сдача и заключение, снабжение отряда и офицеров, развитие навыков, ограничения урона огнестрела и торговый журнал.

Сборка экспериментальная: запуск, море, палуба и тюрьма проверены игроком, остальные сценарии и совместимость с другими Mac продолжаем проверять. После смены разрешения перезапустите игру, если появились рамки или неполный интерфейс.

### Разработка

Команды сборки приведены в [Build from source](#build-from-source), порядок работы — в [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md).

[История изменений](CHANGELOG.md)

Основано на [Corsairs Remaster](https://github.com/iddictive/Corsairs-Remaster), автор — Mikhail Drozdov (iddictive).

Это неофициальный некоммерческий фанатский проект, не связанный с правообладателями оригинальной игры. Все авторы, лицензии и источники, а также куда писать правообладателю: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
