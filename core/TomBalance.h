#pragma once

#include <array>

#include "Pitch.h"
#include "Ramp.h"
#include "Settings.h"

namespace drumit
{

// Тело, обертон, гул и слабая палочка каждого удара томов (ТЗ, 6.3). Удар и нота ищутся во входе
// без задержки, поправки ставятся по времени удара в выходящем звуке.
class TomBalance
{
public:
    void prepare (double sampleRate);
    // текущий удар забывается, статистика атак остаётся
    void reset();
    void forget();
    // attackDb - уже заданный подъём атаки: вместе с поправкой палочки не больше 5 дБ
    void update (const Settings& settings, float attackDb, bool restart);
    // sinceHit - мс от начала удара в выходящем звуке
    // key - дорожка до выравнивания громкости, keyGain - выравнивание
    void process (const float* key, float keyGain, float* frame, int channels, bool onset, double sinceHit);

private:
    // x + (g - 1) * полоса: усиление меняется на каждом отсчёте без пересчёта фильтра
    struct Lift
    {
        Filter band;
        float peakDb = 0.0f; // цель для текущего удара
        float nowDb = 0.0f, fromDb = 0.0f;
        bool on = false;
        void start (double rate, double hz, double q, float db);
        void process (float* frame, int channels, float db);
    };

    struct Hit
    {
        float ratioDb, levelDb;
    };

    void listen (const float* key, float keyGain, int channels, bool onset);
    void judgeStick();
    void judgeNote (float quietest);
    void judgeTail();

    double rate = 0.0;
    bool automatic = true;
    Ramp depth, hum, stickRoom, share;

    // анализ
    Pitch pitch;
    Filter bodyBand, stickBand, lowBand;
    float bodyPower = 0.0f, stickPower = 0.0f, powerStep = 0.0f;
    std::array<float, 4> bodyPast {}, stickPast {}; // раз в 1 мс
    float bodyBefore = 0.0f, stickBefore = 0.0f, bodyPeak = 0.0f, stickPeak = 0.0f;
    double bodyEnergy = 0.0, stickEnergy = 0.0, early = 0.0, late = 0.0;
    int now = -1, millisecond = 1, tick = 0;
    size_t pastAt = 0;
    Hit current {};
    std::array<Hit, 8> hits {};
    size_t count = 0, next = 0;

    // поправки текущего удара
    float note = 0.0f, bodyWeight = 0.0f, harmonic = 0.0f;
    Lift body, overtone, tail, stick;
    Filter noteBand, harmonicBand;
    std::array<float, 2> notePower {};
    float notePowerStep = 0.0f;
    int sinceOnset = 0, release = 1;
};

} // namespace drumit
