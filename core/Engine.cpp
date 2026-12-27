#include "Engine.h"

#include <algorithm>
#include <cmath>

namespace drumit
{

namespace
{
constexpr double rampSeconds = 0.020;
// поиск начала удара 3 мс и запас 1 мс для Offset сэмпла
constexpr double detectorSeconds = 0.004;

float toGain (float db) { return db == 0.0f ? 1.0f : std::pow (10.0f, db / 20.0f); }
} // namespace

void Ramp::prepare (double sampleRate)
{
    length = std::max (1, static_cast<int> (sampleRate * rampSeconds));
    snap (goal);
}

void Ramp::set (float target)
{
    if (target == goal)
        return;

    goal = target;
    left = length;
    step = (goal - current) / static_cast<float> (length);
}

void Ramp::snap (float target)
{
    current = goal = target;
    left = 0;
}

float Ramp::next()
{
    if (left > 0)
        current = --left == 0 ? goal : current + step;

    return current;
}

int Engine::latency (Mode mode, double sampleRate)
{
    const bool detects = mode == Mode::kick || mode == Mode::snare;
    return detects ? static_cast<int> (std::ceil (sampleRate * detectorSeconds)) : 0;
}

void Engine::prepare (double sampleRate)
{
    rate = sampleRate;

    int size = 1;
    while (size <= latency (Mode::kick, sampleRate))
        size *= 2;

    mask = size - 1;
    for (auto& channel : history)
        channel.assign (static_cast<size_t> (size), 0.0f);

    for (auto* ramp : { &delayFade, &input, &output, &wet })
        ramp->prepare (sampleRate);

    reset();
}

void Engine::reset()
{
    for (auto& channel : history)
        std::fill (channel.begin(), channel.end(), 0.0f);

    writeAt = 0;
    fresh = true;
}

void Engine::process (float* const* audio, int channels, int frames, const Settings& settings)
{
    const int wantedDelay = latency (settings.mode, rate);
    // до выбора режима сигнал проходит без изменений, как при обходе
    const float wantedWet = settings.bypass || settings.mode == Mode::none ? 0.0f : 1.0f;

    if (fresh)
    {
        delay = nextDelay = wantedDelay;
        delayFade.snap (0.0f);
        input.snap (toGain (settings.inputDb));
        output.snap (toGain (settings.outputDb));
        wet.snap (wantedWet);
        fresh = false;
    }

    input.set (toGain (settings.inputDb));
    output.set (toGain (settings.outputDb));
    wet.set (wantedWet);

    channels = std::min (channels, maxChannels);

    for (int i = 0; i < frames; ++i)
    {
        // новый режим - новая задержка: плавный переход между двумя точками чтения
        if (! delayFade.moving() && nextDelay != wantedDelay)
        {
            nextDelay = wantedDelay;
            delayFade.snap (0.0f);
            delayFade.set (1.0f);
        }

        const float fade = delayFade.next();
        const float gain = input.next() * output.next();
        const float amount = wet.next();

        for (int c = 0; c < channels; ++c)
        {
            auto& line = history[static_cast<size_t> (c)];
            const auto at = [&] (int back) { return line[static_cast<size_t> ((writeAt - back) & mask)]; };

            line[static_cast<size_t> (writeAt)] = audio[c][i];

            float dry = at (delay);
            if (nextDelay != delay)
                dry += (at (nextDelay) - dry) * fade;

            audio[c][i] = dry + (dry * gain - dry) * amount;
        }

        if (nextDelay != delay && ! delayFade.moving())
            delay = nextDelay;

        writeAt = (writeAt + 1) & mask;
    }
}

} // namespace drumit
