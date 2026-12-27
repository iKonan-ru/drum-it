#include "Pitch.h"

#include <algorithm>
#include <cmath>

namespace drumit
{

namespace
{
constexpr double workingRate = 3000.0;
constexpr double highestOvertone = 300.0;
constexpr float overBackgroundDb = 6.0f, overSecondDb = 3.0f;
// ширина максимума на уровне -6 дБ: у одиночного тона 2/T, у двух соседних нот больше
constexpr double narrowest = 0.9, widest = 1.12;
} // namespace

void Pitch::prepare (double sampleRate, const Range& newRange)
{
    range = newRange;
    every = std::max (1, static_cast<int> (std::lround (sampleRate / workingRate)));
    first = static_cast<int> (sampleRate * range.fromMs / 1000.0);
    length = static_cast<int> (sampleRate * (range.toMs - range.fromMs) / 1000.0) / every;
    bins = static_cast<size_t> ((highestOvertone - firstHz) / gridHz) + 1;

    constexpr double pi = 3.14159265358979323846;
    const auto points = static_cast<size_t> (length);
    cosines.resize (points * bins);
    sines.resize (points * bins);
    for (size_t n = 0; n < points; ++n)
    {
        const double window = 0.5 - 0.5 * std::cos (2.0 * pi * (static_cast<double> (n) + 0.5) / length);
        for (size_t k = 0; k < bins; ++k)
        {
            const double angle = 2.0 * pi * (firstHz + gridHz * static_cast<double> (k))
                                 * static_cast<double> (n) * every / sampleRate;
            cosines[n * bins + k] = static_cast<float> (window * std::cos (angle));
            sines[n * bins + k] = static_cast<float> (window * std::sin (angle));
        }
    }

    for (size_t c = 0; c < 2; ++c)
    {
        real[c].assign (bins, 0.0f);
        imaginary[c].assign (bins, 0.0f);
    }
    power.assign (bins, 0.0f);
    for (auto& filter : smooth)
        filter.set (Shape::lowPass, sampleRate, 600.0, 0.7, 0.0, 0);
    reset();
}

void Pitch::reset()
{
    now = -1;
    for (auto& filter : smooth)
        filter.reset();
}

void Pitch::start()
{
    now = 0;
    for (size_t c = 0; c < 2; ++c)
    {
        std::fill (real[c].begin(), real[c].end(), 0.0f);
        std::fill (imaginary[c].begin(), imaginary[c].end(), 0.0f);
    }
}

bool Pitch::process (const float* key, int channels)
{
    std::array<float, 2> x {};
    for (size_t c = 0; c < static_cast<size_t> (channels); ++c)
        x[c] = smooth[1].process (c, smooth[0].process (c, key[c]));

    if (now < 0)
        return false;

    const int inside = now++ - first;
    if (inside < 0 || inside % every != 0)
        return false;

    const int point = inside / every;
    if (point >= length)
    {
        now = -1;
        find();
        return true;
    }

    const float* cosine = cosines.data() + static_cast<size_t> (point) * bins;
    const float* sine = sines.data() + static_cast<size_t> (point) * bins;
    for (size_t c = 0; c < static_cast<size_t> (channels); ++c)
        for (size_t k = 0; k < bins; ++k)
        {
            real[c][k] += x[c] * cosine[k];
            imaginary[c][k] += x[c] * sine[k];
        }
    return false;
}

float Pitch::powerAt (double frequency) const
{
    const double at = std::clamp ((frequency - firstHz) / gridHz, 0.0, static_cast<double> (bins - 1) - 0.001);
    const auto k = static_cast<size_t> (at);
    return power[k] + (power[k + 1] - power[k]) * static_cast<float> (at - static_cast<double> (k));
}

void Pitch::find()
{
    hz = 0.0f;
    overtoneDb = 0.0f;

    for (size_t k = 0; k < bins; ++k)
    {
        float sum = 1.0e-12f;
        for (size_t c = 0; c < 2; ++c)
            sum += real[c][k] * real[c][k] + imaginary[c][k] * imaginary[c][k];
        power[k] = 10.0f * std::log10 (sum);
    }

    const auto top = static_cast<size_t> (std::max_element (power.begin(), power.end()) - power.begin());
    if (top == 0 || top + 1 == bins)
        return;

    // вершина параболы через три точки
    const auto peakAt = [&] (size_t k) {
        const float a = power[k - 1], b = power[k], c = power[k + 1];
        const float bend = a - 2.0f * b + c;
        const float shift = bend < 0.0f ? 0.5f * (a - c) / bend : 0.0f;
        return firstHz + gridHz * (static_cast<double> (k) + static_cast<double> (shift));
    };
    const double note = peakAt (top);
    if (note < range.lowestHz || note > range.highestHz)
        return;

    // две близкие ноты сливаются в один широкий максимум
    const float level = power[top], edge = level - 6.0f;
    size_t left = top, right = top;
    while (left > 0 && power[left] > edge)
        --left;
    while (right + 1 < bins && power[right] > edge)
        ++right;
    if (power[left] > edge || power[right] > edge)
        return;
    const double width = gridHz * (static_cast<double> (right - left)
                                   - static_cast<double> ((edge - power[left]) / (power[left + 1] - power[left]))
                                   - static_cast<double> ((edge - power[right]) / (power[right - 1] - power[right])));
    const double lobe = 2000.0 / (range.toMs - range.fromMs);
    if (width < lobe * narrowest || width > lobe * widest)
        return;

    float background = 0.0f;
    int counted = 0;
    for (size_t k = 0; k < bins; ++k)
    {
        const double here = firstHz + gridHz * static_cast<double> (k);
        if (std::abs (here - note) < lobe)
            continue;
        background += std::pow (10.0f, power[k] / 10.0f);
        ++counted;

        // отдельный пик сопоставимой силы, если это не гармоника ноты
        const bool peak = k > 0 && k + 1 < bins && power[k] >= power[k - 1] && power[k] >= power[k + 1];
        if (! peak || power[k] < level - overSecondDb)
            continue;
        const double ratio = peakAt (k) / note;
        if (std::abs (ratio - 2.0) > 0.16 && std::abs (ratio - 3.0) > 0.24)
            return;
    }
    if (level - 10.0f * std::log10 (background / static_cast<float> (std::max (counted, 1))) < overBackgroundDb)
        return;

    hz = static_cast<float> (note);
    overtoneDb = powerAt (2.0 * note) - level;
}

} // namespace drumit
