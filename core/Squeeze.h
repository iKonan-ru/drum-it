#pragma once

#include <array>

#include "Filter.h"
#include "Ramp.h"
#include "Settings.h"

namespace drumit
{

// Многополосное сжатие в обе стороны, как в OTT: низ, середина и верх сжимаются порознь, громкое прижимается к
// уровню полосы, тихое подтягивается к нему. Полосы в сумме дают исходный звук: без сжатия он не меняется.
class Squeeze
{
public:
    void prepare (double sampleRate);
    void reset();
    // раз в controlStep; depth - 0...1, при 1 - полные пределы режима
    void set (Mode mode, float depth, bool snap);
    // ahead - тот же звук раньше на опережение режима: подъём тихого уходит до начала удара
    void process (const float* ahead, float* frame, int channels);
    // наибольшее действующее ослабление полосы, дБ
    float reduction() const;

private:
    static constexpr int stride = 8; // усиление считается раз в столько отсчётов, между ними - плавно

    struct Band
    {
        std::array<float, 2> power {};
        float coming = 0.0f; // мощность ближайшего пика впереди
        float powerRise = 0.0f, powerFall = 0.0f, release = 0.0f, fall = 0.0f, rise = 0.0f;
        float gainDb = 0.0f;              // при полной глубине
        float gain = 1.0f, step = 0.0f;
    };

    double rate = 0.0;
    Mode mode = Mode::none;
    struct Split
    {
        Filter low, high;
        std::array<std::array<float, 2>, 3> process (const float* frame, int channels);
    };
    Split now, next;
    std::array<Band, 3> bands;
    Ramp depth;
    float forget = 0.0f;
    int untilGain = 0;
};

} // namespace drumit
