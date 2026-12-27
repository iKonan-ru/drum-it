#include "Sound.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "Trigger.h"

namespace drumit
{

double findMarker (const Sound& source)
{
    const auto at = [&] (int i) {
        float peak = 0.0f;
        for (int c = 0; c < source.channels; ++c)
            peak = std::max (peak, std::abs (source.audio[static_cast<size_t> (c)][static_cast<size_t> (i)]));
        return peak;
    };

    float loudest = 0.0f;
    for (int i = 0; i < source.length(); ++i)
        loudest = std::max (loudest, at (i));
    if (loudest <= 0.0f)
        return 0.0;

    // тишина и шум перед ударом пропускаются
    int from = 0;
    while (at (from) < 0.1f * loudest)
        ++from;
    const int to = std::min (source.length(), from + std::max (1, static_cast<int> (source.rate * attackMs / 1000.0)));
    return findAttack (at, from, to, std::max (0, from - static_cast<int> (source.rate * 0.001))).start;
}

namespace
{
// sinc под окном Кайзера: таблица на половину ширины
constexpr int crossings = 24, tableStep = 512;

const std::vector<float>& kernel()
{
    static const auto table = [] {
        const auto bessel = [] (double x) {
            double sum = 1.0, part = 1.0;
            for (int k = 1; k < 40; ++k)
                sum += part *= (x / (2.0 * k)) * (x / (2.0 * k));
            return sum;
        };
        constexpr double beta = 9.0;
        std::vector<float> values (crossings * tableStep + 2, 0.0f);
        for (int i = 0; i < crossings * tableStep; ++i)
        {
            const double x = static_cast<double> (i) / tableStep, t = x / crossings, angle = std::numbers::pi * x;
            values[static_cast<size_t> (i)] = static_cast<float> ((i == 0 ? 1.0 : std::sin (angle) / angle)
                                                                  * bessel (beta * std::sqrt (1.0 - t * t)) / bessel (beta));
        }
        return values;
    }();
    return table;
}
} // namespace

Sound renderSound (const Sound& source, double marker, double rate, double semitones)
{
    // исходных отсчётов на один новый
    const double ratio = source.rate / rate * std::pow (2.0, semitones / 12.0);
    Sound result;
    if (ratio == 1.0 && marker == std::floor (marker))
    {
        result = source;
        result.marker = static_cast<int> (marker);
        return result;
    }

    result.channels = source.channels;
    result.rate = rate;
    result.marker = static_cast<int> (std::ceil (marker / ratio));
    const double first = marker - result.marker * ratio;
    const int length = std::max (0, static_cast<int> (std::ceil ((source.length() - first) / ratio)));

    // при подъёме высоты срез опускается, чтобы верх не отразился
    const double cutoff = std::min (1.0, 1.0 / ratio), reach = crossings / cutoff;
    const auto& table = kernel();

    for (size_t c = 0; c < static_cast<size_t> (source.channels); ++c)
    {
        const auto& in = source.audio[c];
        auto& out = result.audio[c];
        out.resize (static_cast<size_t> (length));
        for (int i = 0; i < length; ++i)
        {
            const double centre = first + i * ratio;
            const int from = std::max (0, static_cast<int> (std::ceil (centre - reach))),
                      to = std::min (source.length() - 1, static_cast<int> (std::floor (centre + reach)));
            double sum = 0.0;
            for (int k = from; k <= to; ++k)
            {
                const double place = std::abs (k - centre) * cutoff * tableStep;
                const auto index = static_cast<size_t> (place);
                if (index >= table.size() - 1)
                    continue;
                const float part = static_cast<float> (place - static_cast<double> (index));
                sum += in[static_cast<size_t> (k)] * (table[index] + (table[index + 1] - table[index]) * part);
            }
            out[static_cast<size_t> (i)] = static_cast<float> (sum * cutoff);
        }
    }
    return result;
}

} // namespace drumit
