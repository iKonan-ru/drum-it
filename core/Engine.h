#pragma once

#include <array>
#include <atomic>
#include <vector>

#include "AutoGain.h"
#include "Dynamics.h"
#include "HitLevel.h"
#include "HitTrace.h"
#include "Layers.h"
#include "Ramp.h"
#include "Settings.h"
#include "Shaper.h"
#include "Space.h"
#include "Tone.h"
#include "Trigger.h"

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
    // звон рабочего, Гц; 0 - не найден
    std::array<float, SnareRing::most> snareRings() const;
    void restoreSnareRings (const std::array<float, SnareRing::most>& hz);
    // пик обычного удара на входе, dBFS; 0 - ещё нет
    float hitLevelDb() const { return shownHit.load (std::memory_order_relaxed); }
    void restoreHitLevel (float db);
    // наибольшее подавление за последний блок, дБ
    float reductionDb() const { return shownReduction.load (std::memory_order_relaxed); }

    // громкость и удары для панели Layer; пишется в режимах Kick и Snare
    HitTrace hitTrace;

    // проигрыватель сэмплов режима Kick или Snare
    Layers& layersOf (Mode mode) { return players[mode == Mode::snare ? 1 : 0]; }
    const Layers& layersOf (Mode mode) const { return players[mode == Mode::snare ? 1 : 0]; }

private:
    void control (bool switching);
    void follow();
    void launch (const Trigger::Hit& hit);
    void trace (float peak);

    double rate = 0.0;
    std::array<std::vector<float>, maxChannels> history;
    std::array<std::vector<float>, maxChannels> added; // сэмплы: Auto Gain сравнивает с ними же
    std::vector<float> levels; // множители выравнивания: на выходе вычитается ровно то, что прибавлено
    int mask = 0, writeAt = 0;
    int delay = 0, nextDelay = 0;
    Ramp delayFade, input, output, wet;
    Settings active; // действующие настройки: новый режим вступает, когда обработка заглушена
    Tone tone;
    Dynamics dynamics;
    Shaper saturation { Shaper::Curve::saturation }, peaks { Shaper::Curve::peaks };
    Space space;
    AutoGain autoGain;
    HitLevel hitLevel;
    Trigger trigger;
    HitTrace::Moment moment; // копится, пока не пройдёт отрезок
    float momentPeak = 0.0f;
    int momentLeft = 0;
    std::array<Layers, 2> players;
    float levelDb = 0.0f, level = 1.0f, levelGoal = 1.0f, levelStep = 0.0f;
    std::array<std::atomic<float>, SnareRing::most> shownRings {}, restoredRings {};
    std::atomic<bool> restoringRings { false };
    Ramp gainRamp;
    Ramp peakRoom; // во сколько раз ниже становится звук перед контролем пиков
    std::atomic<float> shownGain { 0.0f }, restoredGain { 0.0f };
    std::atomic<float> shownTone { 0.0f }, restoredTone { 0.0f }, shownReduction { 0.0f };
    std::atomic<float> shownHit { 0.0f }, restoredHit { 0.0f };
    std::atomic<bool> restoring { false }, restoringTone { false }, restoringHit { false };
    int lead = 0; // опережение детектора: обработка читает звук раньше, чем он выйдет
    int shaping = 0; // задержка насыщения и контроля пиков
    int untilControl = 0;
    int filling = 0; // отсчётов до возврата обработки: новые линии задержки ещё пусты
    bool fresh = true;
};

} // namespace drumit
