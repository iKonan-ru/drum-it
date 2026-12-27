#include "SnareRing.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace drumit
{

namespace
{
constexpr double workingRate = 6000.0;
constexpr double fromMs = 50.0, toMs = 250.0; // сам удар и его тело уже позади
constexpr double lowestHz = 240.0, highestHz = 1500.0;
constexpr int enough = 4, memory = 12;        // ударов до первого решения и в среднем
constexpr float activePower = 1.0e-7f;        // хвост тише -70 дБ ничего не говорит
constexpr float leastDb = -20.0f, overBackgroundDb = 8.0f;
constexpr float keepDb = 3.0f;                // найденное держится и чуть слабее порога

float toDb (float power) { return 10.0f * std::log10 (std::max (power, 1.0e-12f)); }
} // namespace

void SnareRing::prepare (double sampleRate)
{
    every = std::max (1, static_cast<int> (std::lround (sampleRate / workingRate)));
    first = static_cast<int> (sampleRate * fromMs / 1000.0);
    length = static_cast<int> (sampleRate * (toMs - fromMs) / 1000.0) / every;
    for (size_t k = 0; k < bins; ++k)
    {
        const double angle = 2.0 * std::numbers::pi * (firstHz + gridHz * static_cast<double> (k)) * every / sampleRate;
        turnCosine[k] = static_cast<float> (std::cos (angle));
        turnSine[k] = static_cast<float> (std::sin (angle));
    }
    for (auto& filter : smooth)
        filter.set (Shape::lowPass, sampleRate, 2000.0, 0.7, 0.0, 0);
    usual = {};
    count = 0;
    reset();
}

void SnareRing::reset()
{
    now = -1;
    for (auto& filter : smooth)
        filter.reset();
}

void SnareRing::restore (const std::array<float, most>& hz)
{
    for (size_t i = 0; i < most; ++i)
        rings[i] = hz[i] >= static_cast<float> (lowestHz) && hz[i] <= static_cast<float> (highestHz) ? hz[i] : 0.0f;
    usual = {};
    count = 0;
}

void SnareRing::process (const float* key, float keyGain, int channels, bool onset)
{
    std::array<float, 2> x {};
    for (size_t c = 0; c < static_cast<size_t> (channels); ++c)
        x[c] = smooth[1].process (c, smooth[0].process (c, key[c]));

    // следующий удар раньше конца хвоста отменяет анализ
    if (onset)
    {
        now = 0;
        cosine.fill (1.0f);
        sine.fill (0.0f);
        real = imaginary = {};
        energy = 0.0f;
    }
    if (now < 0)
        return;

    const int inside = now++ - first;
    if (inside < 0 || inside % every != 0)
        return;
    const int point = inside / every;
    if (point >= length)
    {
        now = -1;
        find (activePower / (keyGain * keyGain));
        return;
    }

    const auto window = static_cast<float> (0.5 - 0.5 * std::cos (2.0 * std::numbers::pi * (point + 0.5) / length));
    for (size_t c = 0; c < static_cast<size_t> (channels); ++c)
    {
        const float value = x[c] * window;
        energy += value * value;
        for (size_t k = 0; k < bins; ++k)
        {
            real[c][k] += value * cosine[k];
            imaginary[c][k] += value * sine[k];
        }
    }
    for (size_t k = 0; k < bins; ++k)
    {
        const float turned = cosine[k] * turnCosine[k] - sine[k] * turnSine[k];
        sine[k] = sine[k] * turnCosine[k] + cosine[k] * turnSine[k];
        cosine[k] = turned;
    }
}

void SnareRing::find (float quietest)
{
    if (energy < quietest * static_cast<float> (length))
        return;

    // одиночный тон даёт 1
    count = std::min (count + 1, memory);
    const float whole = energy * static_cast<float> (length) / 3.0f;
    for (size_t k = 0; k < bins; ++k)
    {
        float power = 0.0f;
        for (size_t c = 0; c < 2; ++c)
            power += real[c][k] * real[c][k] + imaginary[c][k] * imaginary[c][k];
        usual[k] += (power / whole - usual[k]) / static_cast<float> (count);
    }
    if (count < enough)
        return;

    const auto near = [] (float a, float b) { return a > 0.0f && b > 0.0f && std::max (a / b, b / a) < 1.06f; };
    struct Peak
    {
        float hz = 0.0f, db = -100.0f;
    };
    std::array<Peak, most> best {};
    for (size_t k = 1; k + 1 < bins; ++k)
    {
        const double middle = firstHz + gridHz * static_cast<double> (k);
        if (middle < lowestHz || middle > highestHz || usual[k] < usual[k - 1] || usual[k] < usual[k + 1])
            continue;

        // окружение - от 60 до 200 Гц в обе стороны
        float background = 0.0f;
        int counted = 0;
        for (size_t j = k < 20 ? 0 : k - 20; j < std::min (bins, k + 21); ++j)
            if (std::max (j, k) - std::min (j, k) >= 6)
            {
                background += usual[j];
                ++counted;
            }

        const float a = toDb (usual[k - 1]), b = toDb (usual[k]), c = toDb (usual[k + 1]), bend = a - 2.0f * b + c;
        const Peak peak { static_cast<float> (middle + gridHz * static_cast<double> (bend < 0.0f ? 0.5f * (a - c) / bend : 0.0f)), b };
        const float ease = std::any_of (rings.begin(), rings.end(), [&] (float hz) { return near (hz, peak.hz); }) ? keepDb : 0.0f;
        if (peak.db < leastDb - ease || peak.db - toDb (background / static_cast<float> (counted)) < overBackgroundDb - ease)
            continue;

        if (peak.db > best[0].db)
            best = { peak, best[0] };
        else if (peak.db > best[1].db)
            best[1] = peak;
    }

    // найденное раньше остаётся на своём месте: полосы не меняются ролями
    if (near (best[0].hz, rings[1]) || near (best[1].hz, rings[0]))
        std::swap (best[0], best[1]);
    for (size_t i = 0; i < most; ++i)
        rings[i] = best[i].hz;
}

} // namespace drumit
