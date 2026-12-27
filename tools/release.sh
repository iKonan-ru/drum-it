#!/bin/bash
# Релиз: tools/release.sh <X.Y.Z | X.Y.Z-beta.N>
#
# Раздел "## <версия> - не выпущена" в CHANGELOG.md должен быть: его текст - описание релиза на GitHub.
# Скрипт ставит дату и версию в CMakeLists.txt, запускает tools/check.sh (ему нужен PLUGINVAL), делает коммит,
# отправляет main и тег v<версия>. Дальше работает .github/workflows/release.yml.
set -euo pipefail
cd "$(dirname "$0")/.."
ver="${1:?версия X.Y.Z или X.Y.Z-beta.N}"
echo "$ver" | grep -qE '^[0-9]+\.[0-9]+\.[0-9]+(-beta\.[0-9]+)?$' || { echo "версия $ver: нужна X.Y.Z или X.Y.Z-beta.N"; exit 1; }
[ "$(git branch --show-current)" = main ] || { echo "релиз - только из main"; exit 1; }
git rev-parse -q --verify "refs/tags/v$ver" >/dev/null && { echo "тег v$ver уже есть"; exit 1; }
[ -z "$(git status --porcelain)" ] || { echo "есть незакоммиченные правки"; exit 1; }
grep -qxF "## $ver - не выпущена" CHANGELOG.md || { echo "в CHANGELOG.md нет раздела ## $ver - не выпущена"; exit 1; }

sed -i "s/^## $ver - не выпущена$/## $ver - $(date +%d.%m.%Y)/" CHANGELOG.md
sed -i -E "s/^set\(DRUMIT_VERSION .*\)$/set(DRUMIT_VERSION $ver)/" CMakeLists.txt
tools/check.sh
git add CHANGELOG.md CMakeLists.txt
git commit -q -m "Релиз $ver"
git push -q origin main
git tag -a "v$ver" -m "v$ver"
git push -q origin "v$ver"
echo "тег v$ver отправлен, сборка: https://github.com/iKonan-ru/drum-it/actions"
