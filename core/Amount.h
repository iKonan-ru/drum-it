#pragma once

#include <algorithm>
#include <array>

namespace drumit
{

// значения ручки в положениях 0 / 50 / 100 при Amount 50%
struct Range3
{
    float low, mid, high;

    float at (float knob) const
    {
        const float x = knob / 50.0f;
        return x <= 1.0f ? low + (mid - low) * x : mid + (high - mid) * (x - 1.0f);
    }
};

// коэффициент Amount при 0, 25, 50, 75 и 100% (ТЗ, раздел 4)
struct AmountLaw
{
    std::array<float, 5> k;

    float factor (float amount) const
    {
        const float x = std::clamp (amount, 0.0f, 100.0f) / 25.0f;
        const auto i = std::min (static_cast<size_t> (x), size_t { 3 });
        return k[i] + (k[i + 1] - k[i]) * (x - static_cast<float> (i));
    }

    // выше 50% значение приходит к пределу ровно на 100%: у ручки нет мёртвого хода
    float apply (float value, float amount, float lowest, float highest) const
    {
        const float v = std::clamp (value, lowest, highest);
        const float now = factor (amount);

        if (amount <= 50.0f)
            return v * now;

        const float end = std::clamp (v * k[4], lowest, highest);
        return v + (end - v) * (now - 1.0f) / (k[4] - 1.0f);
    }
};

namespace law
{
inline constexpr AmountLaw eq { { 0.0f, 0.55f, 1.0f, 1.3f, 1.6f } };
inline constexpr AmountLaw transient { { 0.0f, 0.45f, 1.0f, 1.3f, 1.55f } };
inline constexpr AmountLaw compression { { 0.0f, 0.5f, 1.0f, 1.35f, 1.65f } }; // предел подавления
inline constexpr AmountLaw blend { { 0.0f, 0.35f, 1.0f, 1.5f, 2.0f } };        // доля сатурации и глубина сжатия по полосам
inline constexpr AmountLaw space { { 0.0f, 0.6f, 1.0f, 1.2f, 1.4f } }; // возврат комнаты и Width
} // namespace law

} // namespace drumit
