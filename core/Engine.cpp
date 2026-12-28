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
        case Mode::overheads:
        case Mode::room:
            return static_cast<int> (sampleRate * attackSeconds);
        case Mode::toms:
        case Mode::percussion:
            // вместе с одной нелинейностью - те же 1 мс
            return static_cast<int> (sampleRate * attackSeconds) - Shaper::latency;
        case Mode::drumBus:
            // нелинейностей две, вместе с ними - те же 1 мс
            return static_cast<int> (sampleRate * attackSeconds) - 2 * Shaper::latency;
        case Mode::none:
            break;
    }
    return 0;
}

bool saturates (Mode mode)
{
    return mode == Mode::kick || mode == Mode::snare || mode == Mode::percussion || mode == Mode::drumBus;
}

bool hasLayers (Mode mode) { return mode == Mode::kick || mode == Mode::snare; }

// пик первых 3 мс тише полного: тело бочки набирает силу дольше
float earlyDb (Mode mode) { return mode == Mode::kick ? -5.0f : -1.0f; }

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

    hitLevel.prepare (sampleRate);

    int size = 1;
    while (size <= latency (Mode::kick, sampleRate))
        size *= 2;

    mask = size - 1;
    for (auto& channel : history)
        channel.assign (static_cast<size_t> (size), 0.0f);
    for (auto& channel : added)
        channel.assign (static_cast<size_t> (size), 0.0f);
    levels.assign (static_cast<size_t> (size), 1.0f);

    for (auto* ramp : { &delayFade, &input, &output, &wet, &gainRamp, &peakRoom })
        ramp->prepare (sampleRate);

    tone.prepare (sampleRate);
    dynamics.prepare (sampleRate);
    saturation.prepare (sampleRate);
    peaks.prepare (sampleRate);
    space.prepare (sampleRate);
    autoGain.prepare (sampleRate);
    trigger.prepare (sampleRate);
    for (auto& player : players)
        player.prepare (sampleRate);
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
    hitLevel.reset();
    trigger.reset();
    for (auto& player : players)
        player.reset();
    for (auto& channel : added)
        std::fill (channel.begin(), channel.end(), 0.0f);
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

std::array<float, SnareRing::most> Engine::snareRings() const
{
    std::array<float, SnareRing::most> hz {};
    for (size_t i = 0; i < hz.size(); ++i)
        hz[i] = shownRings[i].load (std::memory_order_relaxed);
    return hz;
}

void Engine::restoreSnareRings (const std::array<float, SnareRing::most>& hz)
{
    for (size_t i = 0; i < hz.size(); ++i)
    {
        shownRings[i].store (hz[i]);
        restoredRings[i].store (hz[i]);
    }
    restoringRings.store (true);
}

void Engine::restoreHitLevel (float db)
{
    shownHit.store (db);
    restoredHit.store (db);
    restoringHit.store (true);
}

// Выравнивание громкости меняется плавно, и только перед внезапно громким ударом снижается сразу
void Engine::follow()
{
    // первый удар сразу обрабатывается в полную силу, иначе начало тихой дорожки звучало бы иначе, чем громкой
    const bool first = shownHit.load (std::memory_order_relaxed) == 0.0f && hitLevel.foundDb() != 0.0f;
    shownHit.store (hitLevel.foundDb(), std::memory_order_relaxed);

    // при Amount 0 выравнивать нечего: сигнал остаётся исходным до последнего бита
    const float wanted = active.amount > 0.0f ? hitLevel.gainDb() : 0.0f;
    const float step = static_cast<float> (Tone::controlStep * 40.0 / rate); // 40 дБ в секунду
    levelDb = fresh || first || (wanted < levelDb && hitLevel.urgent()) ? wanted : std::clamp (wanted, levelDb - step, levelDb + step);
    level = levelGoal;
    levelGoal = toGain (levelDb);
    if (fresh)
    {
        level = levelGoal;
        std::fill (levels.begin(), levels.end(), level);
    }
    levelStep = (levelGoal - level) / static_cast<float> (Tone::controlStep);
}

// Сэмплы звучат в громкости дорожки: удар обычной силы - так, будто пик дорожки равен HitLevel::reference
void Engine::launch (const Trigger::Hit& hit)
{
    const float peak = 20.0f * std::log10 (hit.peak) - earlyDb (active.mode);
    // первый удар на дорожке считается обычным
    const float usual = hitLevel.foundDb() == 0.0f || hitLevel.urgent() ? peak : hitLevel.foundDb();
    moment.hit = std::max (moment.hit, peak - usual);
    moment.tooSoon = hit.tooSoon;
    if (! hit.fires())
        return;
    const float force = std::clamp (peak - usual, -36.0f, 3.0f) * active.layers.dynamics / 100.0f;
    // звук к этому месту задержан на опережение детектора и насыщение
    layersOf (active.mode).trigger (lead + Shaper::latency - hit.ago, toGain (usual - HitLevel::reference + force));
}

void Engine::trace (float peak)
{
    momentPeak = std::max (momentPeak, peak);
    if (--momentLeft > 0)
        return;
    if (const float usual = hitLevel.foundDb(); usual != 0.0f)
        moment.level = std::max (20.0f * std::log10 (std::max (momentPeak, 1.0e-6f)) - usual, HitTrace::nothing);
    hitTrace.write (moment);
    moment = {};
    momentPeak = 0.0f;
    momentLeft = static_cast<int> (rate * HitTrace::momentMs / 1000.0);
}

void Engine::control (bool switching)
{
    // раньше всего остального: от найденной громкости зависят сэмплы и контроль пиков
    if (restoringHit.exchange (false))
    {
        hitLevel.restore (restoredHit.load());
        levelDb = hitLevel.gainDb();
    }
    const Settings& settings = active;
    if (hasLayers (settings.mode))
    {
        const float usual = hitLevel.foundDb();
        trigger.set (toGain (usual == 0.0f ? -60.0f : usual + earlyDb (settings.mode) + settings.layers.thresholdDb),
                     settings.layers.retriggerMs);
        layersOf (settings.mode).update (settings.layers, toGain (usual == 0.0f ? 0.0f : usual - HitLevel::reference), fresh || switching);
    }
    if (restoringTone.exchange (false))
        dynamics.kickTone.restore (restoredTone.load());
    if (restoringRings.exchange (false))
        dynamics.snareRing.restore ({ restoredRings[0].load(), restoredRings[1].load() });
    dynamics.update (settings, lead, Tone::controlStep);
    tone.update (settings, dynamics.kickTone.depthHz());
    shownTone.store (dynamics.kickTone.found(), std::memory_order_relaxed);
    for (size_t i = 0; i < shownRings.size(); ++i)
        shownRings[i].store (dynamics.snareRing.found()[i], std::memory_order_relaxed);
    saturation.set (saturates (settings.mode) ? Dynamics::saturation (settings) : 0.0f, settings.highQuality,
                    settings.mode == Mode::drumBus ? Shaper::busDrive : Shaper::usualDrive);
    // пока громкость дорожки не найдена, предел стоял бы не на своём месте
    peaks.set (limitsPeaks (settings.mode) && hitLevel.foundDb() != 0.0f ? std::min (settings.amount / 50.0f, 1.0f) : 0.0f, settings.highQuality);

    // предел пиков поднимается вместе с атакой, иначе он съел бы прибавку удара; на шине он на 6 дБ ниже:
    // плотность установки - от среза пиков, а не от поднятых хвостов
    const float lower = settings.mode == Mode::drumBus ? 6.0f : 0.0f;
    const float room = toGain (lower - 0.75f * std::max (0.0f, Dynamics::shifts (settings)[0].db));
    fresh ? peakRoom.snap (room) : peakRoom.set (room);

    if (settings.mode == Mode::snare)
    {
        // комната по характерам: Tight, Punch, Big
        constexpr std::array<float, 3> size { 0.6f, 1.0f, 1.4f };
        const float part = Range3 { 0, 0.09f, 0.35f }.at (settings.macros[3]) * size[static_cast<size_t> (settings.character)];
        space.set (law::space.apply (part, settings.amount, 0.0f, 1.0f), Range3 { 0.32f, 0.48f, 0.8f }.at (settings.macros[3]), 14.0f, fresh);
    }
    else if (settings.mode == Mode::percussion)
    {
        const float part = Range3 { 0, 0.07f, 0.28f }.at (settings.macros[3]);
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
        shaping = latency (active.mode, rate) - lead;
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
            shaping = latency (active.mode, rate) - lead;
            saturation.reset();
            peaks.reset();
            space.reset();
            trigger.reset();
            for (auto& player : players)
                player.reset();
            for (auto& channel : added)
                std::fill (channel.begin(), channel.end(), 0.0f);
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
            follow();
            fresh = false;
            untilControl = Tone::controlStep - 1;
            reduction = std::max (reduction, dynamics.reduction());
        }

        const float fade = delayFade.next();
        const float inputGain = input.next();
        const float outputGain = output.next();
        const float amount = wet.next();
        const float correction = gainRamp.next();
        const float room = peakRoom.next();

        // громкость на входе обработки и та же - к моменту, когда звук прошёл насыщение и контроль пиков
        level += levelStep;
        levels[static_cast<size_t> (writeAt)] = level;
        const auto levelAt = [&] (int back) { return levels[static_cast<size_t> ((writeAt - back) & mask)]; };
        const float levelInside = levelAt (saturates (active.mode) ? Shaper::latency : 0);
        const float levelAfter = levelAt (shaping);
        float peak = 0.0f;

        std::array<float, maxChannels> key {}, dryFrame {}, before {}, frame {};

        for (int c = 0; c < channels; ++c)
        {
            auto& line = history[static_cast<size_t> (c)];
            const auto at = [&] (int back) { return line[static_cast<size_t> ((writeAt - back) & mask)]; };

            line[static_cast<size_t> (writeAt)] = audio[c][i];

            float dry = at (delay);
            if (nextDelay != delay)
                dry += (at (nextDelay) - dry) * fade;

            peak = std::max (peak, std::abs (audio[c][i]));
            key[static_cast<size_t> (c)] = audio[c][i] * inputGain * level;
            dryFrame[static_cast<size_t> (c)] = dry;
            before[static_cast<size_t> (c)] = dry * inputGain;
            frame[static_cast<size_t> (c)] = at (lead) * inputGain;
        }

        // выравнивание - только вокруг того, что зависит от громкости: фильтры и комната помнят прошлый звук
        // и при смене множителя дали бы толчок
        const auto scale = [&] (float gain) {
            for (auto& x : frame)
                x *= gain;
        };

        tone.processCut (frame.data(), channels);
        scale (level);
        dynamics.process (key.data(), frame.data(), channels, level, hitLevel.foundDb() == 0.0f);
        hitLevel.process (peak, dynamics.hit());
        if (saturates (active.mode))
            saturation.process (frame.data(), channels);
        scale (1.0f / levelInside);
        if (hasLayers (active.mode))
        {
            if (Trigger::Hit hit; trigger.process (peak, dynamics.hit(), hit))
                launch (hit);
            trace (peak);
            std::array<float, maxChannels> layer {};
            layersOf (active.mode).process (layer.data(), frame.data(), channels);
            for (size_t c = 0; c < static_cast<size_t> (channels); ++c)
            {
                // Input двигает живой звук и сэмплы вместе
                layer[c] *= inputGain;
                frame[c] += layer[c];
                added[c][static_cast<size_t> (writeAt)] = layer[c];
                before[c] += added[c][static_cast<size_t> ((writeAt - (shaping - Shaper::latency)) & mask)];
            }
        }
        tone.process (frame.data(), channels);
        if (active.mode == Mode::snare || active.mode == Mode::percussion)
            space.process (frame.data(), channels);
        if (limitsPeaks (active.mode))
        {
            scale (levelInside * room);
            peaks.process (frame.data(), channels);
            scale (1.0f / (levelAfter * room));
        }
        autoGain.measure (before.data(), frame.data(), channels, levelAfter);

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
