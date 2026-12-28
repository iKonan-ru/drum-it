#include "Squeeze.h"

#include <algorithm>
#include <cmath>

namespace drumit
{

namespace
{
struct Limits
{
    float levelDb = -30.0f;         // к этому уровню стягивается полоса; RMS после приведения громкости
    float upDb = 0.0f, downDb = 0.0f;
};
using Bands = std::array<Limits, 3>;

// уровни - по отдельным дорожкам барабанов, пределы - при полной глубине
const Bands& limitsOf (Mode mode)
{
    static constexpr std::array<Bands, 9> table { {
        {},
        { { { -26, 6, 9 }, { -36, 9, 12 }, { -46, 10, 12 } } },   // Kick
        { { { -46, 3, 8 }, { -30, 12, 12 }, { -38, 14, 12 } } },  // Snare
        { { { -65, 0, 0 }, { -38, 7, 12 }, { -28, 14, 14 } } },   // Hi-Hat
        { { { -32, 0, 9 }, { -32, 10, 4 }, { -48, 9, 12 } } },   // Toms: сильнее прижатая середина съедает тело
        { { { -40, 5, 9 }, { -28, 13, 14 }, { -26, 15, 14 } } },  // Overheads
        { { { -32, 8, 10 }, { -28, 15, 14 }, { -30, 15, 14 } } }, // Room
        { { { -60, 0, 9 }, { -50, 8, 12 }, { -26, 13, 13 } } },   // Percussion
        { { { -30, 9, 10 }, { -32, 14, 14 }, { -36, 14, 13 } } }, // Drum Bus
    } };
    return table[static_cast<size_t> (mode)];
}

constexpr float kneeDb = 2.0f, upSlope = 0.65f, downSlope = 0.8f;
// намного тише полосы - уже не хвост, а шум и чужие барабаны: их не поднимать. У отдельных барабанов чужого больше
constexpr float noiseFade = 12.0f;
float noiseFrom (Mode mode) { return mode == Mode::kick || mode == Mode::snare || mode == Mode::toms ? 16.0f : 26.0f; }

float onePole (double ms, double samplesPerSecond)
{
    return static_cast<float> (1.0 - std::exp (-1000.0 / (ms * samplesPerSecond)));
}

float wantedDb (float levelDb, const Limits& limits, float quiet)
{
    const float over = levelDb - limits.levelDb;
    if (over > kneeDb)
        return -std::min ((over - kneeDb) * downSlope, limits.downDb);
    if (over > -kneeDb)
        return 0.0f;
    const float faded = std::clamp (1.0f - (-over - quiet) / noiseFade, 0.0f, 1.0f);
    return std::min ((-over - kneeDb) * upSlope, limits.upDb) * faded;
}
} // namespace

void Squeeze::prepare (double sampleRate)
{
    rate = sampleRate;
    for (auto* split : { &now, &next })
    {
        split->low.set (Shape::lowPass, sampleRate, 120.0, 0.5, 0.0, 0);
        split->high.set (Shape::highPass, sampleRate, 2500.0, 0.5, 0.0, 0);
    }
    forget = 1.0f - onePole (3.0, sampleRate);
    depth.prepare (sampleRate);

    // мс: рост и спад замера, снятие подъёма, прижатие, возврат. Подъём уходит сразу, чтобы не раздувать начало удара,
    // а прижатие запаздывает и пропускает сам удар
    constexpr std::array<std::array<double, 5>, 3> times { { { 3, 10, 0.6, 12, 170 }, { 0.5, 6, 0.3, 5, 110 }, { 0.2, 4, 0.2, 2.5, 80 } } };
    for (size_t i = 0; i < bands.size(); ++i)
    {
        bands[i].powerRise = onePole (times[i][0], sampleRate);
        bands[i].powerFall = onePole (times[i][1], sampleRate);
        bands[i].release = onePole (times[i][2], sampleRate / stride);
        bands[i].fall = onePole (times[i][3], sampleRate / stride);
        bands[i].rise = onePole (times[i][4], sampleRate / stride);
    }
    reset();
}

void Squeeze::reset()
{
    for (auto* split : { &now, &next })
    {
        split->low.reset();
        split->high.reset();
    }
    for (auto& band : bands)
    {
        band.power = {};
        band.coming = band.gainDb = band.step = 0.0f;
        band.gain = 1.0f;
    }
    untilGain = 0;
}

void Squeeze::set (Mode newMode, float newDepth, bool snap)
{
    mode = newMode;
    snap ? depth.snap (newDepth) : depth.set (newDepth);
}

float Squeeze::reduction() const
{
    float deepest = 0.0f;
    for (const auto& band : bands)
        deepest = std::max (deepest, -band.gainDb);
    return deepest * depth.value();
}

std::array<std::array<float, 2>, 3> Squeeze::Split::process (const float* frame, int channels)
{
    std::array<std::array<float, 2>, 3> parts {};
    for (size_t c = 0; c < static_cast<size_t> (channels); ++c)
    {
        parts[0][c] = low.process (c, frame[c]);
        parts[2][c] = high.process (c, frame[c]);
        parts[1][c] = frame[c] - parts[0][c] - parts[2][c];
    }
    return parts;
}

void Squeeze::process (const float* ahead, float* frame, int channels)
{
    const float part = depth.next();
    if (part == 0.0f && ! depth.moving())
        return;

    const auto split = now.process (frame, channels), early = next.process (ahead, channels);

    const bool turn = --untilGain < 0;
    if (turn)
        untilGain = stride - 1;

    const auto& limits = limitsOf (mode);
    for (size_t i = 0; i < bands.size(); ++i)
    {
        auto& band = bands[i];
        band.coming *= forget;
        for (size_t c = 0; c < static_cast<size_t> (channels); ++c)
        {
            const float power = split[i][c] * split[i][c];
            band.power[c] += (power - band.power[c]) * (power > band.power[c] ? band.powerRise : band.powerFall);
            // пик синуса на 3 дБ выше её RMS
            band.coming = std::max (band.coming, 0.5f * early[i][c] * early[i][c]);
        }

        if (turn)
        {
            const float loudest = channels == 2 ? std::max (band.power[0], band.power[1]) : band.power[0];
            const auto wantedAt = [&] (float power) {
                return wantedDb (10.0f * std::log10 (std::max (power, 1.0e-12f)), limits[i], noiseFrom (mode));
            };
            float wanted = wantedAt (loudest);
            if (wanted > 0.0f && band.coming > loudest)
                wanted = std::clamp (wantedAt (band.coming), 0.0f, wanted);
            if (band.gainDb > std::max (wanted, 0.0f))
                band.gainDb += (std::max (wanted, 0.0f) - band.gainDb) * band.release;
            band.gainDb += (wanted - band.gainDb) * (wanted < band.gainDb ? band.fall : band.rise);
            band.step = (std::exp (band.gainDb * part * 0.11512925f) - band.gain) / stride;
        }
        band.gain += band.step;

        for (size_t c = 0; c < static_cast<size_t> (channels); ++c)
            frame[c] += (band.gain - 1.0f) * split[i][c];
    }
}

} // namespace drumit
