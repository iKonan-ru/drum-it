#pragma once

#include <array>
#include <atomic>
#include <vector>

#include "AutoGain.h"
#include "Dynamics.h"
#include "Ramp.h"
#include "Settings.h"
#include "Shaper.h"
#include "Space.h"
#include "Tone.h"

namespace drumit
{

// Один канал сведения. Обработка режима, уровни, обход и задержка.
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

    // найденная автогромкость, дБ: показывается в окне и хранится в проекте; из любого потока
    float autoGainDb() const { return shownGain.load (std::memory_order_relaxed); }
    void restoreAutoGain (float db);
    // найденный тон бочки, Гц; 0 - ещё нет
    float kickToneHz() const { return shownTone.load (std::memory_order_relaxed); }
    void restoreKickTone (float hz);
    // наибольшее подавление за последний блок, дБ
    float reductionDb() const { return shownReduction.load (std::memory_order_relaxed); }

private:
    void control (bool switching);

    double rate = 0.0;
    std::array<std::vector<float>, maxChannels> history;
    int mask = 0, writeAt = 0;
    int delay = 0, nextDelay = 0;
    Ramp delayFade, input, output, wet;
    Settings active; // действующие настройки: новый режим вступает, когда обработка заглушена
    Tone tone;
    Dynamics dynamics;
    Shaper saturation { Shaper::Curve::saturation }, peaks { Shaper::Curve::peaks };
    Space space;
    AutoGain autoGain;
    Ramp gainRamp;
    std::atomic<float> shownGain { 0.0f }, restoredGain { 0.0f };
    std::atomic<float> shownTone { 0.0f }, restoredTone { 0.0f }, shownReduction { 0.0f };
    std::atomic<bool> restoring { false }, restoringTone { false };
    int lead = 0; // опережение детектора: обработка читает звук раньше, чем он выйдет
    int untilControl = 0;
    int filling = 0; // отсчётов до возврата обработки: новые линии задержки ещё пусты
    bool fresh = true;
};

} // namespace drumit
