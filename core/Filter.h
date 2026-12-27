#pragma once

#include <array>
#include <cmath>
#include <complex>

namespace drumit
{

enum class Shape { bell, lowShelf, highShelf, highPass, lowPass, bandPass };

// Фильтр TPT/SVF (A. Simper, Cytomic): устойчив, когда частота и усиление меняются на ходу.
// При 0 дБ колокол и полки отдают вход без изменений. Усиление переходит к новому за glide отсчётов.
class Filter
{
public:
    void set (Shape shape, double sampleRate, double hz, double q, double db, int glide)
    {
        constexpr double pi = 3.14159265358979323846;
        const double a = std::pow (10.0, db / 40.0);
        double g = std::tan (pi * std::min (hz, sampleRate * 0.49) / sampleRate);
        double k = 1.0 / q;
        double m0 = 1.0, m1 = 0.0, m2 = 0.0;

        switch (shape)
        {
            case Shape::bell:
                k /= a;
                m0 = 1.0, m1 = k * (a * a - 1.0), m2 = 0.0;
                break;
            case Shape::lowShelf:
                g /= std::sqrt (a);
                m0 = 1.0, m1 = k * (a - 1.0), m2 = a * a - 1.0;
                break;
            case Shape::highShelf:
                g *= std::sqrt (a);
                m0 = a * a, m1 = k * (1.0 - a) * a, m2 = 1.0 - a * a;
                break;
            case Shape::highPass:
                m0 = 1.0, m1 = -k, m2 = -1.0;
                break;
            case Shape::lowPass:
                m0 = 0.0, m1 = 0.0, m2 = 1.0;
                break;
            case Shape::bandPass: // в центре полосы - 0 дБ
                m0 = 0.0, m1 = k, m2 = 0.0;
                break;
        }

        a1 = 1.0 / (1.0 + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;

        target = { m0, m1, m2 };
        left = glide;
        if (glide == 0)
            mix = target;
        else
            for (size_t i = 0; i < mix.size(); ++i)
                step[i] = (target[i] - mix[i]) / glide;
    }

    // раз в отсчёт, до process
    void advance()
    {
        if (left == 0)
            return;

        if (--left == 0)
            mix = target;
        else
            for (size_t i = 0; i < mix.size(); ++i)
                mix[i] += step[i];
    }

    void reset() { state = {}; }

    // усиление на частоте, дБ: для графика
    double responseDb (double hz, double sampleRate) const
    {
        const double g = a2 / a1, k = (1.0 / a1 - 1.0) / g - g;
        const std::complex<double> s (0.0, std::tan (3.14159265358979323846 * hz / sampleRate) / g);
        const auto all = target[0] + (target[1] * s + target[2]) / (s * s + k * s + 1.0);
        return 20.0 * std::log10 (std::abs (all) + 1.0e-9);
    }

    float process (size_t channel, float in)
    {
        auto& [s1, s2] = state[channel];
        const double v3 = in - s2;
        const double v1 = a1 * s1 + a2 * v3;
        const double v2 = s2 + a2 * s1 + a3 * v3;
        s1 = 2.0 * v1 - s1;
        s2 = 2.0 * v2 - s2;
        return static_cast<float> (mix[0] * in + mix[1] * v1 + mix[2] * v2);
    }

private:
    double a1 = 1.0, a2 = 0.0, a3 = 0.0;
    std::array<double, 3> mix { 1.0, 0.0, 0.0 }, target = mix, step {};
    int left = 0;
    std::array<std::array<double, 2>, 2> state {};
};

} // namespace drumit
