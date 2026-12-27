#include "DynamicBand.h"

#include <algorithm>
#include <cmath>

namespace drumit
{

namespace
{
constexpr float activePower = 1.0e-5f; // -50 dBFS
constexpr float slope = 0.5f;
constexpr float allowedDb = -10.0f;     // полоса относительно полного сигнала
constexpr float allowedAboveUsual = 3.0f; // полоса относительно своего среднего

float onePole (double ms, double sampleRate)
{
    return static_cast<float> (1.0 - std::exp (-1000.0 / (ms * sampleRate)));
}
} // namespace

void DynamicBand::prepare (double sampleRate)
{
    rate = sampleRate;
    wholeStep = onePole (10.0, sampleRate);
    usualStep = onePole (500.0, sampleRate);
    started = false;
    usualKnown = false;
    reset();
}

// среднее отношение при скачке транспорта сохраняется
void DynamicBand::reset()
{
    band.reset();
    bandPower = wholePower = {};
    cutDb = 0.0f;
}

void DynamicBand::set (const Setup& next)
{
    if (! started || next.hz != setup.hz || next.q != setup.q)
    {
        band.set (Shape::bandPass, rate, next.hz, next.q, 0.0, 0);
        band.reset();
        bandStep = onePole (next.hz < 1000.0 ? 10.0 : 2.0, rate);
        usualKnown = false;
        started = true;
    }

    setup = next;
    rise = onePole (setup.attackMs, rate);
    fall = onePole (setup.releaseMs, rate);
}

void DynamicBand::process (float* frame, int channels, bool allowed)
{
    std::array<float, 2> part {};
    float ratioDb = -100.0f;
    bool active = false;

    for (int c = 0; c < channels; ++c)
    {
        const auto i = static_cast<size_t> (c);
        part[i] = band.process (i, frame[c]);
        bandPower[i] += (part[i] * part[i] - bandPower[i]) * bandStep;
        wholePower[i] += (frame[c] * frame[c] - wholePower[i]) * wholeStep;
    }

    const float whole = std::max (wholePower[0], wholePower[1]);
    if (whole > activePower)
    {
        active = true;
        ratioDb = 10.0f * std::log10 (std::max (std::max (bandPower[0], bandPower[1]), 1.0e-12f) / whole);
    }

    float wanted = 0.0f;
    if (active)
    {
        float limit = allowedDb;
        if (setup.againstItself)
        {
            if (! usualKnown)
                usualDb = ratioDb;
            usualKnown = true;
            usualDb += (ratioDb - usualDb) * usualStep;
            limit = usualDb + allowedAboveUsual;
        }
        if (allowed)
            wanted = std::clamp ((ratioDb - limit) * slope, 0.0f, setup.limitDb);
    }

    cutDb += (wanted - cutDb) * (wanted > cutDb ? rise : fall);
    if (wanted <= 0.0f && cutDb < 1.0e-4f)
    {
        cutDb = 0.0f;
        return;
    }

    const float less = std::exp (cutDb * -0.11512925f) - 1.0f;
    for (int c = 0; c < channels; ++c)
        frame[c] += less * part[static_cast<size_t> (c)];
}

} // namespace drumit
