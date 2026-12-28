#pragma once

#include <array>
#include <vector>

#include "Amount.h"
#include "DynamicBand.h"
#include "Filter.h"
#include "KickTone.h"
#include "Ramp.h"
#include "Settings.h"
#include "SnareRing.h"
#include "Squeeze.h"
#include "TomBalance.h"

namespace drumit
{

// Начало удара: сигнал заметно громче своего максимума за последние 12 мс. Смотрит на весь сигнал и
// отдельно на верх: щелчок колотушки или палочки виден и поверх гулкого хвоста прошлого удара.
// Не зависит от порога сэмплов.
class OnsetDetector
{
public:
    void prepare (double sampleRate);
    void reset();
    // тише quietest - уже не удар; обычно это -50 dBFS
    bool process (const float* frame, int channels, float quietest = 0.00316f);

private:
    // максимумы по отрезкам в 1 мс
    struct Recent
    {
        std::array<float, 13> bins {};
        float past = 0.0f;
        void add (float peak, size_t bin) { bins[bin] = std::max (bins[bin], peak); }
        void start (size_t bin);
    };

    Recent whole, top;
    Filter topFilter;
    size_t bin = 0;
    int binLength = 1, inBin = 0;
    int apart = 1, since = 0;
    // верх сглажен за 0,5 мс: шум пружины и тарелок ровнее щелчка; уровни недавних ударов
    float topLevel = 0.0f, topStep = 0.0f;
    float loudest = 0.0f, topLoudest = 0.0f, forget = 0.0f;
};

// Атака и хвост: усиление по времени от начала удара, без порога громкости.
// Новый удар возвращает хвост к атаке за время подхода, а не скачком.
class Transient
{
public:
    struct Zones
    {
        double attackEnd = 0.0;                                 // мс
        double tailStart = 0.0, tailFull = 0.0, tailEnd = 0.0; // мс; подъём после конца спадает, ослабление держится
        double clickEnd = 0.0;                                  // мс; щелчок - самое начало удара, только верх
    };

    void prepare (double sampleRate);
    void reset();
    // lookahead - на сколько отсчётов детектор опережает звук
    void set (const Zones& zones, float attackDb, float tailDb, float clickDb, int lookahead, bool snap);
    // усиление атаки, хвоста и щелчка для текущего отсчёта
    void next (bool onset);
    float attack = 1.0f, tail = 1.0f, click = 1.0f;
    // мс от начала удара в выходящем звуке; до первого удара - много
    double sinceHit() const { return idle ? 1.0e6 : now; }

private:
    double rate = 0.0;
    Zones zones;
    Ramp attackDb, tailDb, clickDb;
    int wait = -1, hold = 0, approach = 1;
    double now = 0.0, before = 0.0; // мс от начала удара; сколько до него в момент подхода
    bool idle = true;          // ударов ещё не было
    float fromAttack = 0.0f, fromTail = 0.0f, fromClick = 0.0f, lastAttack = 0.0f, lastTail = 0.0f, lastClick = 0.0f;
    int since = 0;
};

// Компрессор прямой схемы (Giannoulis, Massberg, Reiss, 2012): расчёт в дБ, колено 6 дБ, RMS 10 мс,
// предел подавления. Одно управление на оба канала - по сильнейшему.
class Compressor
{
public:
    struct Setup
    {
        float thresholdDb = -18.0f, ratio = 2.0f;
        double attackMs = 20.0, releaseMs = 100.0, keyCutHz = 0.0;
        float limitDb = 0.0f, makeupDb = 0.0f;
    };

    void prepare (double sampleRate);
    void reset();
    void set (const Setup& setup);
    // раз в controlStep: порог следует за средним уровнем активной игры
    void adapt (int samples);
    // множитель усиления; подавление в дБ - reduction()
    float process (const float* frame, int channels);
    float reduction() const { return gainDb; }

private:
    double rate = 0.0;
    Setup setup;
    Filter keyCut;
    std::array<float, 2> power {};
    float powerStep = 0.0f, rise = 0.0f, fall = 0.0f, averageStep = 0.0f;
    float gainDb = 0.0f, average = 0.0f, meanPower = 0.0f, thresholdDb = -18.0f;
    bool active = false, started = false;
};

// Динамика режима по таблицам ТЗ, раздел 6
class Dynamics
{
public:
    void prepare (double sampleRate);
    void reset();
    void update (const Settings& settings, int lookahead, int controlStep);
    // key - вход без задержки: по нему ищется начало удара
    // keyGain - во сколько раз key громче дорожки; пока её громкость не найдена, ищутся и очень тихие удары
    void process (const float* key, float* frame, int channels, float keyGain, bool levelUnknown);
    // на последнем отсчёте начался удар
    bool hit() const { return onset; }
    // наибольшее подавление, дБ: многополосное сжатие, компрессор или, где его нет, приглушение резких частот
    float reduction() const;

    // действующие атака, хвост и щелчок: участок удара и усиление
    struct Shift
    {
        int macro = -1;
        float db = 0.0f;
        double fromMs = 0.0, toMs = 0.0;
    };
    static std::array<Shift, 3> shifts (const Settings& settings);
    // доля сатурации 0...1
    static float saturation (const Settings& settings);
    KickTone kickTone;
    SnareRing snareRing;

private:
    void trackIntervals();

    double rate = 0.0;
    Mode mode = Mode::none;
    bool fresh = true;
    OnsetDetector onsets;
    Transient transient;
    std::array<DynamicBand, 2> bands; // приглушение гула, звона и резких частот
    double bandsFrom = 0.0;           // мс от начала удара
    TomBalance tomBalance;
    Squeeze squeeze;
    Compressor main, parallel;
    Filter topSplit, clickSplit, parallelTop;
    Ramp share;
    // хэт: атака действует только на верх, у бочки - только на низ; прибавка Wash ограничена на частых ударах
    bool topOnly = false;
    int sinceHit = 0, lastInterval = 0;
    bool dense = false;
    bool onset = false;
};

} // namespace drumit
