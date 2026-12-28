#pragma once

#include <algorithm>
#include <array>
#include <cmath>

#include "Ramp.h"

namespace drumit
{

// Полуполосный линейно-фазовый фильтр (окно Кайзера, около 60 дБ) для удвоения частоты и обратно.
// Туда и обратно - задержка Taps - 1 отсчётов на удвоенной частоте.
template <int Taps>
class HalfBand
{
    static_assert (Taps % 4 == 3);
    static constexpr int side = (Taps + 1) / 2; // отводы на чётных местах; центральный - отдельно
    static constexpr int centre = (Taps - 1) / 4;

public:
    HalfBand()
    {
        const auto bessel = [] (double x) {
            double sum = 1.0, term = 1.0;
            for (int k = 1; k < 30; ++k)
                sum += term *= (x / (2.0 * k)) * (x / (2.0 * k));
            return sum;
        };

        constexpr double pi = 3.14159265358979323846, beta = 5.65;
        const double middle = (Taps - 1) / 2.0;
        double sum = 0.0;
        std::array<double, static_cast<size_t> (side)> h {};
        for (size_t i = 0; i < h.size(); ++i)
        {
            const double x = 2.0 * static_cast<double> (i) - middle;
            const double r = x / middle;
            h[i] = std::sin (pi * x / 2.0) / (pi * x) * bessel (beta * std::sqrt (std::max (0.0, 1.0 - r * r))) / bessel (beta);
            sum += h[i];
        }
        for (size_t i = 0; i < h.size(); ++i)
            taps[i] = static_cast<float> (h[i] * 0.5 / sum);
    }

    void reset() { inputs = {}, evens = {}, odds = {}; }

    std::array<float, 2> up (float x)
    {
        inputs.push (x);
        return { 2.0f * convolve (inputs), inputs.newest()[centre] };
    }

    float down (float even, float odd)
    {
        evens.push (even);
        const float result = convolve (evens) + 0.5f * odds.newest()[centre];
        odds.push (odd);
        return result;
    }

private:
    static constexpr int padded = (side + 3) / 4 * 4;

    // кольцо с двойной записью: последние отсчёты всегда лежат подряд, от нового к старому
    struct Line
    {
        std::array<float, static_cast<size_t> (2 * side + 4)> data {};
        int at = 0;

        void push (float x)
        {
            at = at == 0 ? side - 1 : at - 1;
            data[static_cast<size_t> (at)] = data[static_cast<size_t> (at + side)] = x;
        }

        const float* newest() const { return data.data() + at; }
    };

    // четыре независимые суммы: компилятор считает их одной командой
    float convolve (const Line& line) const
    {
        const float* x = line.newest();
        std::array<float, 4> sum {};
        for (int i = 0; i < padded; i += 4)
            for (int k = 0; k < 4; ++k)
                sum[static_cast<size_t> (k)] += taps[static_cast<size_t> (i + k)] * x[i + k];
        return (sum[0] + sum[1]) + (sum[2] + sum[3]);
    }

    alignas (16) std::array<float, static_cast<size_t> (padded)> taps {};
    Line inputs, evens, odds;
};

// Нелинейность с подмесом. На повышенной частоте считается только добавка f(x) - x, исходный сигнал
// лишь задерживается: при нулевой доле он проходит без изменений.
class Shaper
{
public:
    enum class Curve { saturation, peaks };

    // одинакова для Standard и High Quality и для всех частот проекта
    static constexpr int latency = 17;
    static constexpr float usualDrive = 2.8183829f, busDrive = 3.9810717f; // +9 и +12 дБ

    explicit Shaper (Curve c) : curve (c) {}

    void prepare (double sampleRate)
    {
        // Standard 2x, High Quality 4x; на 88,2/96 кГц на ступень ниже, выше - без повышения
        lower = sampleRate > 100000.0 ? 2 : sampleRate > 50000.0 ? 1 : 0;
        share.prepare (sampleRate);
        reset();
    }

    void reset()
    {
        for (auto& channel : channels)
            channel.reset();
        fresh = true;
    }

    // drive - раскачка насыщения перед кривой; громкость тихого звука от неё не меняется
    void set (float part, bool highQuality, float newDrive = usualDrive)
    {
        drive = newDrive;
        wantedStages = std::max (0, (highQuality ? 2 : 1) - lower);
        wantedShare = part;

        if (fresh)
        {
            stages = wantedStages;
            share.snap (part);
            fresh = false;
        }
    }

    void process (float* frame, int count)
    {
        // смена качества - через ноль доли, чтобы не было щелчка
        if (stages != wantedStages && share.value() == 0.0f && ! share.moving())
        {
            stages = wantedStages;
            for (auto& channel : channels)
                channel.clearFilters();
        }
        share.set (stages == wantedStages ? wantedShare : 0.0f);
        const float part = share.next();

        for (int c = 0; c < count; ++c)
            frame[c] = channels[static_cast<size_t> (c)].process (frame[c], part, stages, curve, drive);
    }

private:
    static float extra (float x, Curve curve, float drive)
    {
        if (curve == Curve::saturation)
            return std::tanh (x * drive) / drive - x;

        // Колено от -12 dBFS, предел -7 dBFS при обычном ударе -8 dBFS: задевает пики каждого удара,
        // но оставляет место для Punch и акцентов
        constexpr float knee = 0.25118864f, room = 0.44668359f - knee;
        const float size = std::abs (x);
        if (size <= knee)
            return 0.0f;
        const float limited = knee + room * std::tanh ((size - knee) / room);
        return x > 0.0f ? limited - size : size - limited;
    }

    struct Channel
    {
        HalfBand<27> first;           // 13 отсчётов туда и обратно
        HalfBand<15> second;          // 3,5 отсчёта, ещё 0,5 добавляет held
        std::array<float, 2> held {};
        std::array<float, 32> dry {}, late {};
        size_t at = 0;

        void clearFilters()
        {
            first.reset();
            second.reset();
            held = {};
            late = {};
        }

        void reset()
        {
            clearFilters();
            dry = {};
        }

        float process (float x, float part, int stages, Curve curve, float drive)
        {
            float add = 0.0f;
            int missing = latency;

            if (stages == 0)
                add = extra (x, curve, drive);
            else
            {
                auto pair = first.up (x);
                missing -= 13;

                if (stages == 1)
                    pair = { extra (pair[0], curve, drive), extra (pair[1], curve, drive) };
                else
                {
                    missing -= 4;
                    for (auto& y : pair)
                    {
                        const auto fine = second.up (y);
                        y = second.down (held[0], held[1]);
                        held = { extra (fine[0], curve, drive), extra (fine[1], curve, drive) };
                    }
                }
                add = first.down (pair[0], pair[1]);
            }

            at = (at + 1) % dry.size();
            dry[at] = x;
            late[at] = add;
            const auto back = [&] (int n) { return (at + dry.size() - static_cast<size_t> (n)) % dry.size(); };
            return dry[back (latency)] + part * late[back (missing)];
        }
    };

    Curve curve;
    int lower = 0, stages = 1, wantedStages = 1;
    float wantedShare = 0.0f, drive = usualDrive;
    bool fresh = true;
    Ramp share;
    std::array<Channel, 2> channels;
};

} // namespace drumit
