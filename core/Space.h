#pragma once

#include <array>
#include <vector>

#include "Filter.h"
#include "Ramp.h"

namespace drumit
{

// Короткая комната: сеть из восьми задержек с ортогональным смешиванием. Без случайной модуляции,
// поэтому экспорт повторяется. Возврат 100% - по энергии столько же, сколько в исходном звуке.
class Space
{
public:
    void prepare (double sampleRate);
    void reset();
    void set (float amount, float decaySeconds, float preDelayMs, bool snap);
    // добавляет отражения к сигналу; при нулевом возврате и после затухания не считается
    void process (float* frame, int channels);

private:
    static constexpr size_t lines = 8;

    struct Delay
    {
        std::vector<float> data;
        size_t at = 0;
        void prepare (size_t length);
        void clear();
        float swap (float x); // вернуть старейший отсчёт и записать новый
    };

    double rate = 0.0;
    Ramp amount;
    float decay = 0.0f, preDelayMs = 0.0f;
    std::array<std::vector<float>, 2> waiting;
    size_t waitAt = 0, waitLength = 1;
    std::array<std::array<Delay, 3>, 2> diffusers;
    std::array<Delay, lines> loop;
    std::array<float, lines> gains {}, damped {};
    float damping = 0.0f, level = 0.0f;
    Filter low, high;
    float energy = 0.0f, energyStep = 0.0f;
    int quiet = 0; // отсчётов тишины на входе и выходе
    bool sleeping = true;
};

} // namespace drumit
