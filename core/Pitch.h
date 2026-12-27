#pragma once

#include <array>
#include <vector>

#include "Filter.h"

namespace drumit
{

// Основной тон одного удара: спектр окна Ханна после начала удара. Сумма мощностей каналов не зависит
// от панорамы и фазы. Считается понемногу на каждом отсчёте, без скачка нагрузки в конце окна.
class Pitch
{
public:
    struct Range
    {
        double lowestHz, highestHz; // где может быть нота
        double fromMs, toMs;        // окно после начала удара
    };

    void prepare (double sampleRate, const Range& range);
    void reset();
    // новый удар отменяет прошлый анализ
    void start();
    // true - окно закончилось, hz и overtoneDb готовы
    bool process (const float* key, int channels);

    float hz = 0.0f;           // 0 - нота не определилась
    float overtoneDb = 0.0f;   // удвоенная частота относительно ноты

private:
    void find();
    float powerAt (double frequency) const;

    static constexpr double gridHz = 5.0, firstHz = 20.0;

    Range range {};
    int every = 1, first = 0, length = 0;
    int now = -1; // отсчётов от начала удара; -1 - анализа нет
    size_t bins = 0;
    std::vector<float> cosines, sines; // по точкам окна, внутри - по частотам
    std::array<std::vector<float>, 2> real, imaginary;
    std::vector<float> power; // дБ
    std::array<Filter, 2> smooth; // перед прореживанием
};

} // namespace drumit
