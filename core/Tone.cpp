#include "Tone.h"

#include <utility>

#include "Amount.h"

namespace drumit
{

namespace
{
struct Band
{
    int macro = -1;
    Shape shape = Shape::bell;
    double hz = 1000.0, q = 0.7;
    Range3 db {};
    // поправка характера, складывается со значением ручки
    std::array<float, 3> character {};
};

struct ModeTone
{
    float cutHz = 0.0f;
    std::array<Band, 2> bands {};
    int widthMacro = -1;
    Range3 width {};
};

// номера ручек - как в таблицах ТЗ и в списке параметров
const ModeTone& toneOf (Mode mode)
{
    static const std::array<ModeTone, 9> table { {
        {},
        { 0, { { { 0, Shape::lowShelf, 70, 0.7, { -2, 1, 3.5f }, { 0, 1, 0 } },
                 { 2, Shape::bell, 3800, 0.9, { -3, 0.5f, 4 }, { 0, -2.5f, 1.5f } } } } },
        { 0, { { { 0, Shape::bell, 190, 0.85, { -2, 1.5f, 4 }, { -0.5f, 0, 1.5f } },
                 { 2, Shape::bell, 3200, 1.0, { -2, 0.7f, 3 } } } } },
        { 110, { { { 0, Shape::bell, 850, 0.7, { -1, 0.8f, 2.5f } },
                   { 3, Shape::highShelf, 11000, 0.7, { -2, 0, 2 } } } } },
        { 0, { { { 0, Shape::bell, 115, 0.75, { -1.5f, 0, 3 } },
                 { 1, Shape::bell, 3600, 0.9, { -1, 0.5f, 2 } } } } },
        { 90, { { { 0, Shape::bell, 650, 0.7, { -1.5f, 0.5f, 2 } },
                  { 2, Shape::highShelf, 11500, 0.7, { -2, 0, 2 } } } }, 3, { -3, 0, 1.5f } },
        { 55, { { { 2, Shape::highShelf, 4500, 0.7, { -4, -1, 1.5f } } } }, 3, { -3, 0, 1 } },
        { 35, { { { 0, Shape::bell, 340, 0.7, { -2, 0.4f, 2 } },
                  { 2, Shape::highShelf, 5500, 0.7, { -3, 0, 2.5f } } } } },
        {},
    } };
    return table[static_cast<size_t> (mode)];
}

constexpr float maxEqDb = 6.0f;
constexpr float maxWidthDb = 1.5f;
constexpr float lowestCutHz = 10.0f;
} // namespace

void Tone::Smooth::set (float target, int count, bool snap)
{
    if (snap)
    {
        now = goal = target;
        left = 0;
    }
    else if (target != goal)
    {
        goal = target;
        left = count;
        step = (goal - now) / static_cast<float> (count);
    }
}

bool Tone::Smooth::next()
{
    if (left == 0)
        return false;

    now = --left == 0 ? goal : now + step;
    return true;
}

void Tone::prepare (double sampleRate)
{
    rate = sampleRate;
    steps = std::max (1, static_cast<int> (sampleRate * 0.020 / controlStep));
    cutMix.prepare (sampleRate);
    side.prepare (sampleRate);
    reset();
}

void Tone::reset()
{
    cut.reset();
    for (auto& band : bands)
        band.reset();
    fresh = true;
}

std::array<Tone::Point, 2> Tone::points (const Settings& settings, double depthHz)
{
    std::array<Point, 2> result {};
    for (size_t i = 0; i < result.size(); ++i)
    {
        const auto& band = toneOf (settings.mode).bands[i];
        // при включённом Auto Balance телом томов управляет он, а не статическая полоса
        const bool replaced = settings.mode == Mode::toms && band.macro == 0 && settings.autoBalance;
        result[i] = { replaced ? -1 : band.macro, band.shape,
                      settings.mode == Mode::kick && i == 0 ? depthHz : band.hz, band.q, 0.0f };
        if (result[i].macro >= 0)
            result[i].db = law::eq.apply (band.db.at (settings.macros[static_cast<size_t> (band.macro)])
                                              + band.character[static_cast<size_t> (settings.character)],
                                          settings.amount, -maxEqDb, maxEqDb);
    }
    return result;
}

float Tone::cutHz (const Settings& settings)
{
    // срез выходит на рабочую частоту к Amount 25%, а не подмешивается: иначе искажалась бы фаза
    const float full = toneOf (settings.mode).cutHz;
    if (full <= 0.0f || settings.amount <= 0.0f)
        return 0.0f;
    return lowestCutHz + (full - lowestCutHz) * std::min (settings.amount / 25.0f, 1.0f);
}

void Tone::update (const Settings& settings, double depthHz)
{
    const auto& tone = toneOf (settings.mode);
    // смена режима меняет частоты полос: движок в этот момент заглушает обработанный сигнал
    const bool restart = fresh || mode != settings.mode;
    if (restart)
    {
        cut.reset();
        for (auto& band : bands)
            band.reset();
    }
    mode = settings.mode;
    fresh = false;

    const auto knob = [&] (int index) { return settings.macros[static_cast<size_t> (index)]; };

    const auto wanted = points (settings, depthHz);
    for (size_t i = 0; i < bands.size(); ++i)
    {
        const auto& point = wanted[i];
        gains[i].set (point.db, steps, restart);
        const bool moved = std::exchange (hz[i], point.hz) != point.hz;
        if (gains[i].next() || moved || restart)
            bands[i].set (point.shape, rate, point.hz, point.q, gains[i].now, restart ? 0 : controlStep);
    }

    const float wantedCut = cutHz (settings);
    cutNow.set (wantedCut > 0.0f ? wantedCut : lowestCutHz, steps, restart);
    const auto move = [&] (Ramp& ramp, float target) { restart ? ramp.snap (target) : ramp.set (target); };
    move (cutMix, wantedCut > 0.0f ? 1.0f : 0.0f);
    if (cutNow.next() || restart)
        cut.set (Shape::highPass, rate, cutNow.now, 0.7, 0.0, restart ? 0 : controlStep);

    const float widthDb = tone.widthMacro < 0 ? 0.0f
                                              : law::space.apply (tone.width.at (knob (tone.widthMacro)),
                                                                  settings.amount, -maxEqDb, maxWidthDb);
    move (side, widthDb == 0.0f ? 1.0f : std::pow (10.0f, widthDb / 20.0f));
}

void Tone::processCut (float* frame, int channels)
{
    const float amount = cutMix.next();
    cut.advance();

    for (int c = 0; c < channels; ++c)
        frame[c] += (cut.process (static_cast<size_t> (c), frame[c]) - frame[c]) * amount;
}

void Tone::process (float* frame, int channels)
{
    const float sideGain = side.next();
    for (auto& band : bands)
    {
        band.advance();
        for (int c = 0; c < channels; ++c)
            frame[c] = band.process (static_cast<size_t> (c), frame[c]);
    }

    if (channels == 2 && sideGain != 1.0f)
    {
        const float mid = 0.5f * (frame[0] + frame[1]);
        const float sides = 0.5f * (frame[0] - frame[1]) * sideGain;
        frame[0] = mid + sides;
        frame[1] = mid - sides;
    }
}

} // namespace drumit
