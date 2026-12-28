#include "AutoGain.h"

#include <algorithm>

namespace drumit
{

namespace
{
constexpr double activePower = 1.0e-5; // RMS 10 мс выше -50 dBFS
constexpr float limitDb = 18.0f;
constexpr float fastSpeed = 6.0f, calmSpeed = 0.3f; // дБ в секунду
} // namespace

double AutoGain::Meter::power (const float* frame, int channels)
{
    double sum = 0.0;
    for (int c = 0; c < channels; ++c)
    {
        const auto i = static_cast<size_t> (c);
        const double y = cut.process (i, shelf.process (i, frame[c]));
        sum += y * y;
    }
    return sum;
}

void AutoGain::prepare (double sampleRate)
{
    rate = sampleRate;
    gateStep = 1.0 - std::exp (-1.0 / (0.010 * sampleRate));
    windowStep = 1.0 - std::exp (-1.0 / (3.0 * sampleRate));

    for (auto* meter : { &meterBefore, &meterAfter })
    {
        meter->shelf.set (Shape::highShelf, sampleRate, 1682.0, 0.7072, 4.0, 0);
        meter->cut.set (Shape::highPass, sampleRate, 38.1, 0.5003, 0.0, 0);
        meter->shelf.reset();
        meter->cut.reset();
    }
    gate = 0.0;
    powerBefore = powerAfter = 0.0;
    heard = 0;
}

void AutoGain::restart()
{
    powerBefore = powerAfter = 0.0;
    correction = 0.0f;
    heard = 0;
    settled = false;
}

void AutoGain::restore (float db)
{
    restart();
    correction = std::clamp (db, -limitDb, limitDb);
    settled = true;
}

void AutoGain::measure (const float* before, const float* after, int channels, float level)
{
    double plain = 0.0;
    for (int c = 0; c < channels; ++c)
        plain = std::max (plain, static_cast<double> (before[c]) * before[c]);
    plain *= static_cast<double> (level) * level;
    gate += (plain - gate) * gateStep;

    const double a = meterBefore.power (before, channels);
    const double b = meterAfter.power (after, channels);
    if (gate <= activePower)
        return;

    powerBefore += (a - powerBefore) * windowStep;
    powerAfter += (b - powerAfter) * windowStep;
    if (heard < static_cast<int> (rate))
        ++heard;
}

void AutoGain::adapt (int samples)
{
    // первые 0,3 с игры сравнивать ещё нечего
    if (gate <= activePower || heard < static_cast<int> (rate * 0.3) || powerAfter <= 0.0 || powerBefore <= 0.0)
        return;

    const float wanted = std::clamp (static_cast<float> (10.0 * std::log10 (powerBefore / powerAfter)), -limitDb, limitDb);
    const float distance = wanted - correction;
    if (std::abs (distance) < 0.1f && heard >= static_cast<int> (rate))
        settled = true;

    const auto step = static_cast<float> (samples / rate) * (settled ? calmSpeed : fastSpeed);
    correction += std::clamp (distance, -step, step);
}

} // namespace drumit
