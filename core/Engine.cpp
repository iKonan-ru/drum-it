#include "Engine.h"

#include <algorithm>
#include <cmath>

namespace drumit
{

namespace
{
// поиск начала удара 3 мс и запас 1 мс для Offset сэмпла
constexpr double detectorSeconds = 0.004;

float toGain (float db) { return db == 0.0f ? 1.0f : std::pow (10.0f, db / 20.0f); }
} // namespace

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

    tone.prepare (sampleRate);
    reset();
}

void Engine::reset()
{
    for (auto& channel : history)
        std::fill (channel.begin(), channel.end(), 0.0f);

    tone.reset();
    writeAt = 0;
    untilControl = 0;
    fresh = true;
}

void Engine::process (float* const* audio, int channels, int frames, const Settings& settings)
{
    const int wantedDelay = latency (settings.mode, rate);

    if (fresh)
        active = settings;

    // смена режима: обработка гаснет, перестраивается и возвращается
    const Mode previous = active.mode;
    active = settings;
    active.mode = previous;
    const auto wantedWet = [&] {
        // до выбора режима сигнал проходит без изменений, как при обходе
        const bool dry = settings.bypass || active.mode == Mode::none || active.mode != settings.mode;
        return dry ? 0.0f : 1.0f;
    };

    if (fresh)
    {
        delay = nextDelay = wantedDelay;
        delayFade.snap (0.0f);
        input.snap (toGain (settings.inputDb));
        output.snap (toGain (settings.outputDb));
        wet.snap (wantedWet());
        fresh = false;
    }

    input.set (toGain (settings.inputDb));
    output.set (toGain (settings.outputDb));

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

        if (active.mode != settings.mode && wet.value() == 0.0f)
        {
            active.mode = settings.mode;
            untilControl = 0;
        }
        wet.set (wantedWet());

        if (--untilControl < 0)
        {
            tone.update (active);
            untilControl = Tone::controlStep - 1;
        }

        const float fade = delayFade.next();
        const float inputGain = input.next();
        const float outputGain = output.next();
        const float amount = wet.next();

        std::array<float, maxChannels> dryFrame {}, frame {};

        for (int c = 0; c < channels; ++c)
        {
            auto& line = history[static_cast<size_t> (c)];
            const auto at = [&] (int back) { return line[static_cast<size_t> ((writeAt - back) & mask)]; };

            line[static_cast<size_t> (writeAt)] = audio[c][i];

            float dry = at (delay);
            if (nextDelay != delay)
                dry += (at (nextDelay) - dry) * fade;

            dryFrame[static_cast<size_t> (c)] = dry;
            frame[static_cast<size_t> (c)] = dry * inputGain;
        }

        tone.process (frame.data(), channels);

        for (int c = 0; c < channels; ++c)
        {
            const float dry = dryFrame[static_cast<size_t> (c)];
            audio[c][i] = dry + (frame[static_cast<size_t> (c)] * outputGain - dry) * amount;
        }

        if (nextDelay != delay && ! delayFade.moving())
            delay = nextDelay;

        writeAt = (writeAt + 1) & mask;
    }
}

} // namespace drumit
