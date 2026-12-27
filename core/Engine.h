#pragma once

#include <array>
#include <vector>

#include "Dynamics.h"
#include "Ramp.h"
#include "Settings.h"
#include "Tone.h"

namespace drumit
{

// Один канал сведения. Пока: эквализация и динамика режима, уровни, обход и задержка.
class Engine
{
public:
    static constexpr int maxChannels = 2;

    // задержка режима в отсчётах, о ней плагин сообщает DAW
    static int latency (Mode mode, double sampleRate);

    // выделяет память; остальные методы - нет
    void prepare (double sampleRate);
    void reset();
    void process (float* const* audio, int channels, int frames, const Settings& settings);

private:
    double rate = 0.0;
    std::array<std::vector<float>, maxChannels> history;
    int mask = 0, writeAt = 0;
    int delay = 0, nextDelay = 0;
    Ramp delayFade, input, output, wet;
    Settings active; // действующие настройки: новый режим вступает, когда обработка заглушена
    Tone tone;
    Dynamics dynamics;
    int untilControl = 0;
    bool fresh = true;
};

} // namespace drumit
