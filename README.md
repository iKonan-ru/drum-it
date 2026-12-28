# Drum/IT

VST3-плагин для сведения барабанов: один экземпляр на канал, режимы Kick, Snare, Hi-Hat, Toms
и Overheads. Windows 10+ (x64) и macOS 15+ (Apple Silicon и Intel).

![Окно Drum/IT](docs/window.jpg)

- `docs/spec.md` - что умеет плагин и как себя ведёт; `docs/plan.md` - этапы и технологии.
- `core/` - обработка звука на C++20 без JUCE; `plugin/` - параметры, состояние и связь с DAW;
  `plugin/ui/` - окно.
- `design/dark/index.html` - действующий макет окна; `design/render/dark.py` - сцена корпуса (Blender).

## Установка

Архивы для Windows и macOS - на странице [релизов](https://github.com/iKonan-ru/drum-it/releases), внутри
INSTALL.txt. Дальше плагин обновляется сам: щелчок по логотипу, Check now. Пока выходят беты; что изменилось -
в [CHANGELOG.md](CHANGELOG.md).

## Сборка

Нужны CMake 3.24+ и Visual Studio 2022, Xcode 16 или GCC 13+. JUCE скачивается сама.

```
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
```

Плагин - `build/DrumIT_artefacts/Release/VST3/DrumIT.vst3`. Проверки перед коммитом - `tools/check.sh`,
сборка и проверка на Windows и macOS - workflow `build`, на каждую отправку в `main`. Релиз - `tools/release.sh`.

Прогон WAV через обработку без DAW:

```
cmake --build build --config Release --target drumit-render
build/drumit-render_artefacts/Release/drumit-render snare вход.wav выход.wav --amount 60
```

Без параметров программа печатает список ключей.

## Лицензия

[AGPL-3.0](LICENSE). Плагин сделан на [JUCE](https://juce.com), она используется по той же лицензии. Шрифт окна -
[Open Sans](https://github.com/googlefonts/opensans), [SIL OFL 1.1](plugin/assets/OpenSans-OFL.txt). VST - товарный
знак Steinberg Media Technologies GmbH.
