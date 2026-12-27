#pragma once

#include <array>
#include <vector>

namespace drumit
{

// порядок хранится в проектах DAW: новые режимы - только в конец
enum class Mode { none, kick, snare, hiHat, toms, overheads, room, percussion, drumBus };

struct Settings
{
    Mode mode = Mode::none;
    float inputDb = 0.0f;
    float outputDb = 0.0f;
    bool bypass = false;
};

// плавное изменение за 20 мс; в конце значение точно равно цели
class Ramp
{
public:
    void prepare (double sampleRate);
    void set (float target);
    void snap (float target);
    float next();
    float value() const { return current; }
    bool moving() const { return left > 0; }

private:
    float current = 0.0f, goal = 0.0f, step = 0.0f;
    int length = 1, left = 0;
};

// Один канал сведения. Пока без обработки: уровни, обход и задержка режима.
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
    bool fresh = true;
};

} // namespace drumit
