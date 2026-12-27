#pragma once

#include <array>

#include "Filter.h"

namespace drumit
{

// Звон рабочего: до двух частот, которые тянутся в хвосте ударов и заметно выше своего окружения.
// Спектр хвоста копится понемногу на каждом отсчёте и усредняется по ударам.
class SnareRing
{
public:
    static constexpr size_t most = 2;

    void prepare (double sampleRate);
    // текущий удар забывается, найденное остаётся
    void reset();
    // key - дорожка до выравнивания громкости, keyGain - выравнивание
    void process (const float* key, float keyGain, int channels, bool onset);

    // Гц, 0 - не найдено; хранится в проекте
    const std::array<float, most>& found() const { return rings; }
    void restore (const std::array<float, most>& hz);

private:
    void find (float quietest);

    static constexpr double firstHz = 200.0, gridHz = 10.0;
    static constexpr size_t bins = 141; // до 1600 Гц
    using Row = std::array<float, bins>;

    int every = 1, first = 0, length = 1;
    int now = -1; // отсчётов от начала удара; -1 - ждём удар
    std::array<Filter, 2> smooth; // перед прореживанием
    // вращающиеся векторы частот вместо таблиц
    Row cosine {}, sine {}, turnCosine {}, turnSine {};
    std::array<Row, 2> real {}, imaginary {};
    float energy = 0.0f;
    Row usual {}; // средний спектр хвоста относительно всей его энергии
    int count = 0;
    std::array<float, most> rings {};
};

} // namespace drumit
