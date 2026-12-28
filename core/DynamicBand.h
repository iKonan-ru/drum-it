#pragma once

#include <array>

#include "Filter.h"

namespace drumit
{

// Полоса, которая убавляется, только когда выделяется: колокол с подавлением до предела,
// 0,8 дБ на каждый дБ превышения (ТЗ, раздел 5)
class DynamicBand
{
public:
    struct Setup
    {
        double hz = 1000.0, q = 1.0, attackMs = 5.0, releaseMs = 90.0;
        float limitDb = 0.0f;
        // железо и комната: сравнение не с полным сигналом, а со своим же средним за 500 мс
        bool againstItself = false;
        float aboveUsualDb = 2.0f, slope = 0.8f; // запас над средним и доля превышения, которая убавляется
        bool tailOnly = false;    // на новом ударе подавление отпускает быстро: гасится только хвост
        float allowedDb = -10.0f; // громкость полосы относительно полного сигнала, выше - подавление
    };

    void prepare (double sampleRate);
    void reset();
    // другой режим: полоса начинает заново; без этого частота движется плавно
    void restart() { started = false; }
    void set (const Setup& setup);
    // allowed = false - полоса молчит, например на самой атаке рабочего
    void process (float* frame, int channels, bool allowed);
    float reduction() const { return cutDb; }

private:
    double rate = 0.0;
    Setup setup;
    bool started = false;
    Filter band;
    std::array<float, 2> bandPower {}, wholePower {};
    float bandStep = 0.0f, wholeStep = 0.0f, usualStep = 0.0f, rise = 0.0f, fall = 0.0f;
    float usualDb = 0.0f, cutDb = 0.0f;
    bool usualKnown = false;
};

} // namespace drumit
