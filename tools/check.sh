#!/bin/bash
# Проверки перед коммитом: сборка, pluginval (высшая строгость, внутри - валидатор Steinberg),
# только клавиатурные символы в своих файлах. Любой сбой - выход с ошибкой.
#
# PLUGINVAL=<файл>            программа pluginval 2.x
# DRUMIT_CMAKE_ARGS=<ключи>   добавка к настройке CMake, например путь к скачанной JUCE
# CHECK_GUI=1                 проверить и окно (нужен экран)
set -euo pipefail
cd "$(dirname "$0")/.."

# shellcheck disable=SC2086
cmake -B build -DCMAKE_BUILD_TYPE=Release ${DRUMIT_CMAKE_ARGS:-} >/dev/null
cmake --build build --config Release --parallel "${JOBS:-8}" >build/build.log 2>&1 ||
  { grep -E 'error|Error' build/build.log | head -20; exit 1; }
if grep -E '(^|/)(core|plugin)/[A-Za-z]+\.(cpp|h):.*warning' build/build.log; then exit 1; fi

gui=(--skip-gui-tests)
[ "${CHECK_GUI:-}" = 1 ] && gui=()
"${PLUGINVAL:?укажи PLUGINVAL}" validate --strictness-level 10 --rtcheck enabled "${gui[@]}" \
  build/DrumIT_artefacts/Release/VST3/DrumIT.vst3 >build/pluginval.log 2>&1 ||
  { grep -E '!!!|ERROR|FAILED' build/pluginval.log | head -20; exit 1; }
echo "pluginval: пройден"

# в своих файлах только клавиатурные символы (-I: двоичные не проверяются, light.bin похож на текст)
bad="$( (git ls-files; git ls-files --others --exclude-standard) | sort -u | grep -v '\.bin$' |
  xargs -r -d '\n' grep -IlP '[^\x00-\x7F\p{Cyrillic}]' || true)"
[ -z "$bad" ] || { echo "неклавиатурные символы: $bad"; exit 1; }
