#include "Engine.h"

#include <algorithm>
#include <cmath>

namespace drumit
{

namespace
{
// поиск начала удара 3 мс и запас 1 мс для Offset сэмпла
constexpr double detectorSeconds = 0.004;
// опережение, чтобы атака поднималась вместе с ударом, а не после него
constexpr double attackSeconds = 0.001;

float toGain (float db) { return db == 0.0f ? 1.0f : std::pow (10.0f, db / 20.0f); }

int lookahead (Mode mode, double sampleRate)
{
    switch (mode)
    {
        case Mode::kick:
        case Mode::snare:
            return static_cast<int> (std::ceil (sampleRate * detectorSeconds));
        case Mode::hiHat:
        case Mode::room:
            return static_cast<int> (sampleRate * attackSeconds);
        case Mode::toms:
        case Mode::percussion:
            // вместе с одной нелинейностью - те же 1 мс
            return static_cast<int> (sampleRate * attackSeconds) - Shaper::latency;
        case Mode::none:
        case Mode::overheads:
        case Mode::drumBus:
            break;
    }
    return 0;
}

bool saturates (Mode mode)
{
    return mode == Mode::kick || mode == Mode::snare || mode == Mode::percussion || mode == Mode::drumBus;
}

bool limitsPeaks (Mode mode)
{
    return mode == Mode::kick || mode == Mode::snare || mode == Mode::toms || mode == Mode::drumBus;
}
} // namespace

int Engine::latency (Mode mode, double sampleRate)
{
    return lookahead (mode, sampleRate) + Shaper::latency * (int { saturates (mode) } + int { limitsPeaks (mode) });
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

    for (auto* ramp : { &delayFade, &input, &output, &wet, &gainRamp })
        ramp->prepare (sampleRate);

    tone.prepare (sampleRate);
    dynamics.prepare (sampleRate);
    saturation.prepare (sampleRate);
    peaks.prepare (sampleRate);
    space.prepare (sampleRate);
    autoGain.prepare (sampleRate);
    reset();
}

void Engine::reset()
{
    for (auto& channel : history)
        std::fill (channel.begin(), channel.end(), 0.0f);

    tone.reset();
    dynamics.reset();
    saturation.reset();
    peaks.reset();
    space.reset();
    writeAt = 0;
    untilControl = 0;
    filling = 0;
    fresh = true;
}

void Engine::restoreAutoGain (float db)
{
    shownGain.store (db);
    restoredGain.store (db);
    restoring.store (true);
}

void Engine::restoreKickTone (float hz)
{
    shownTone.store (hz);
    restoredTone.store (hz);
    restoringTone.store (true);
}

void Engine::control (bool switching)
{
    const Settings& settings = active;
    if (restoringTone.exchange (false))
        dynamics.kickTone.restore (restoredTone.load());
    dynamics.update (settings, lead, Tone::controlStep);
    tone.update (settings, dynamics.kickTone.depthHz());
    shownTone.store (dynamics.kickTone.found(), std::memory_order_relaxed);
    saturation.set (saturates (settings.mode) ? Dynamics::saturation (settings) : 0.0f, settings.highQuality);
    peaks.set (limitsPeaks (settings.mode) ? std::min (settings.amount / 50.0f, 1.0f) : 0.0f, settings.highQuality);

    if (settings.mode == Mode::snare)
    {
        // комната по характерам: Tight, Punch, Big
        constexpr std::array<float, 3> size { 0.6f, 1.0f, 1.4f };
        const float part = Range3 { 0, 0.05f, 0.12f }.at (settings.macros[3]) * size[static_cast<size_t> (settings.character)];
        space.set (law::space.apply (part, settings.amount, 0.0f, 1.0f), Range3 { 0.32f, 0.48f, 0.8f }.at (settings.macros[3]), 14.0f, fresh);
    }
    else if (settings.mode == Mode::percussion)
    {
        const float part = Range3 { 0, 0.03f, 0.09f }.at (settings.macros[3]);
        space.set (law::space.apply (part, settings.amount, 0.0f, 1.0f), Range3 { 0.25f, 0.35f, 0.55f }.at (settings.macros[3]), 9.0f, fresh);
    }

    // проект мог сменить и режим: значение относится к новому
    if (! switching && restoring.exchange (false))
        autoGain.restore (restoredGain.load());
    autoGain.adapt (Tone::controlStep);
    shownGain.store (autoGain.correctionDb(), std::memory_order_relaxed);

    const bool applied = settings.autoGain && settings.amount > 0.0f;
    const float gain = applied ? toGain (autoGain.correctionDb()) : 1.0f;
    fresh ? gainRamp.snap (gain) : gainRamp.set (gain);
}

void Engine::process (float* const* audio, int channels, int frames, const Settings& settings)
{
    const int wantedDelay = latency (settings.mode, rate);

    // смена режима: обработка с прежними настройками гаснет, перестраивается и возвращается
    if (fresh || active.mode == settings.mode)
    {
        const bool turned = active.amount != settings.amount || active.macros != settings.macros
                            || active.character != settings.character || active.autoBalance != settings.autoBalance
                            || active.adaptiveEq != settings.adaptiveEq;
        if (turned && ! fresh)
            autoGain.hurry();
        active = settings;
    }

    const auto wantedWet = [&] {
        // до выбора режима сигнал проходит без изменений, как при обходе
        const bool dry = settings.bypass || active.mode == Mode::none || active.mode != settings.mode || filling > 0;
        return dry ? 0.0f : 1.0f;
    };

    if (fresh)
    {
        delay = nextDelay = wantedDelay;
        delayFade.snap (0.0f);
        input.snap (toGain (settings.inputDb));
        output.snap (toGain (settings.outputDb));
        wet.snap (wantedWet());
        lead = lookahead (active.mode, rate);
    }

    input.set (toGain (settings.inputDb));
    output.set (toGain (settings.outputDb));

    channels = std::min (channels, maxChannels);
    float reduction = 0.0f;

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
            active = settings;
            lead = lookahead (active.mode, rate);
            saturation.reset();
            peaks.reset();
            space.reset();
            autoGain.restart();
            untilControl = 0;
            filling = static_cast<int> (rate * 0.005);
        }
        if (filling > 0)
            --filling;
        wet.set (wantedWet());

        if (--untilControl < 0)
        {
            control (active.mode != settings.mode);
            fresh = false;
            untilControl = Tone::controlStep - 1;
            reduction = std::max (reduction, dynamics.reduction());
        }

        const float fade = delayFade.next();
        const float inputGain = input.next();
        const float outputGain = output.next();
        const float amount = wet.next();
        const float correction = gainRamp.next();

        std::array<float, maxChannels> key {}, dryFrame {}, before {}, frame {};

        for (int c = 0; c < channels; ++c)
        {
            auto& line = history[static_cast<size_t> (c)];
            const auto at = [&] (int back) { return line[static_cast<size_t> ((writeAt - back) & mask)]; };

            line[static_cast<size_t> (writeAt)] = audio[c][i];

            float dry = at (delay);
            if (nextDelay != delay)
                dry += (at (nextDelay) - dry) * fade;

            key[static_cast<size_t> (c)] = audio[c][i] * inputGain;
            dryFrame[static_cast<size_t> (c)] = dry;
            before[static_cast<size_t> (c)] = dry * inputGain;
            frame[static_cast<size_t> (c)] = at (lead) * inputGain;
        }

        tone.processCut (frame.data(), channels);
        dynamics.process (key.data(), frame.data(), channels);
        if (saturates (active.mode))
            saturation.process (frame.data(), channels);
        tone.process (frame.data(), channels);
        if (active.mode == Mode::snare || active.mode == Mode::percussion)
            space.process (frame.data(), channels);
        if (limitsPeaks (active.mode))
            peaks.process (frame.data(), channels);
        autoGain.measure (before.data(), frame.data(), channels);

        for (int c = 0; c < channels; ++c)
        {
            const float dry = dryFrame[static_cast<size_t> (c)];
            audio[c][i] = dry + (frame[static_cast<size_t> (c)] * correction * outputGain - dry) * amount;
        }

        if (nextDelay != delay && ! delayFade.moving())
            delay = nextDelay;

        writeAt = (writeAt + 1) & mask;
    }
    shownReduction.store (settings.bypass ? 0.0f : reduction, std::memory_order_relaxed);
}

} // namespace drumit
