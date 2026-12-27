#pragma once

#include "Filter.h"
#include "Ramp.h"
#include "Settings.h"

namespace drumit
{

// Статическая эквализация режима: обрезной фильтр, две полосы и ширина стерео (ТЗ, раздел 6)
class Tone
{
public:
    void prepare (double sampleRate);
    void reset();
    // раз в controlStep отсчётов от начала потока: результат не зависит от размера блока DAW
    // depthHz - частота полки Depth у бочки
    void update (const Settings& settings, double depthHz);
    // срез - до динамики, полосы и ширина - после неё
    void processCut (float* frame, int channels);
    void process (float* frame, int channels);

    static constexpr int controlStep = 16;

private:
    struct Smooth
    {
        float now = 0.0f, goal = 0.0f, step = 0.0f;
        int left = 0;
        void set (float target, int steps, bool snap);
        bool next();
    };

    double rate = 0.0;
    int steps = 1;
    Mode mode = Mode::none;
    bool fresh = true;
    Filter cut;
    std::array<Filter, 2> bands;
    std::array<Smooth, 2> gains;
    std::array<double, 2> hz {};
    Smooth cutHz;
    Ramp cutMix, side;
};

} // namespace drumit
