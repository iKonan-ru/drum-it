#include "TomBalance.h"

#include <algorithm>
#include <cmath>

#include "Amount.h"

namespace drumit
{

namespace
{
constexpr float activePower = 1.0e-5f; // -50 dBFS
constexpr double lowHz = 79.0, lowQ = 1.05;     // 50-125 Гц
constexpr double stickHz = 3160.0, stickQ = 1.05; // 2-5 кГц
constexpr float maxAttackDb = 12.0f, maxStickDb = 3.0f;
constexpr float maxEqDb = 12.0f, maxTailDb = 20.0f;

float onePole (double ms, double sampleRate)
{
    return static_cast<float> (1.0 - std::exp (-1000.0 / (ms * sampleRate)));
}

float toDb (double power) { return static_cast<float> (10.0 * std::log10 (std::max (power, 1.0e-15))); }

float smooth (double x)
{
    const auto t = static_cast<float> (std::clamp (x, 0.0, 1.0));
    return t * t * (3.0f - 2.0f * t);
}
} // namespace

void TomBalance::Lift::start (double rate, double hz, double q, float db)
{
    band.set (Shape::bandPass, rate, hz, q, 0.0, 0);
    band.reset();
    peakDb = db;
    on = true;
}

void TomBalance::Lift::process (float* frame, int channels, float db)
{
    nowDb = db;
    const float more = db == 0.0f ? 0.0f : std::exp (db * 0.11512925f) - 1.0f;
    for (int c = 0; c < channels; ++c)
        frame[c] += more * band.process (static_cast<size_t> (c), frame[c]);
}

void TomBalance::prepare (double sampleRate)
{
    rate = sampleRate;
    for (auto* ramp : { &depth, &hum, &stickRoom, &share })
        ramp->prepare (sampleRate);

    pitch.prepare (sampleRate, { 55.0, 240.0, 5.0, 50.0 });
    bodyBand.set (Shape::bandPass, sampleRate, 128.0, 0.52, 0.0, 0); // 55-300 Гц
    stickBand.set (Shape::bandPass, sampleRate, stickHz, stickQ, 0.0, 0);
    lowBand.set (Shape::bandPass, sampleRate, lowHz, lowQ, 0.0, 0);
    powerStep = onePole (5.0, sampleRate);
    notePowerStep = onePole (10.0, sampleRate);
    millisecond = static_cast<int> (sampleRate * 0.001);
    release = static_cast<int> (sampleRate * 0.0015); // поправки прошлого удара уходят за 2 мс с запасом
    forget();
    reset();
}

void TomBalance::reset()
{
    pitch.reset();
    for (auto* filter : { &bodyBand, &stickBand, &lowBand })
        filter->reset();
    bodyPower = stickPower = 0.0f;
    bodyPast = stickPast = {};
    now = -1;
    note = 0.0f;
    harmonic = 0.0f;
    sinceOnset = release;
    for (auto* lift : { &body, &overtone, &tail, &stick })
    {
        lift->on = false;
        lift->peakDb = lift->nowDb = lift->fromDb = 0.0f;
    }
}

void TomBalance::forget() { count = next = 0; }

void TomBalance::update (const Settings& settings, float attackDb, bool restart)
{
    automatic = settings.autoBalance;
    const float amount = settings.amount;
    const auto move = [&] (Ramp& ramp, float target) { restart ? ramp.snap (target) : ramp.set (target); };

    move (share, automatic ? 1.0f : 0.0f);
    // дБ поддержки тела; обертон - пропорционально
    move (depth, law::eq.apply (Range3 { 0, 3, 7 }.at (settings.macros[0]), amount, 0.0f, maxEqDb));
    const Range3 limit = automatic ? Range3 { 0, 8, 16 } : Range3 { 0, 3, 12 };
    move (hum, law::transient.apply (limit.at (settings.macros[3]), amount, 0.0f, maxTailDb));
    move (stickRoom, std::min (law::transient.apply (maxStickDb, amount, 0.0f, maxStickDb),
                               std::max (0.0f, maxAttackDb - attackDb)));
}

void TomBalance::judgeStick()
{
    current = { toDb (stickEnergy) - toDb (bodyEnergy), toDb (stickEnergy + bodyEnergy) };

    // до восьми ударов сравнивать не с чем; один верх без тела - тарелка
    if (! automatic || count < hits.size() || bodyPeak < 2.0f * bodyBefore)
        return;

    const auto median = [&] (float Hit::* field) {
        std::array<float, 8> sorted {};
        for (size_t i = 0; i < sorted.size(); ++i)
            sorted[i] = hits[i].*field;
        std::sort (sorted.begin(), sorted.end());
        return 0.5f * (sorted[3] + sorted[4]);
    };
    const float missing = median (&Hit::ratioDb) - current.ratioDb;
    if (missing > 3.0f && current.levelDb > median (&Hit::levelDb) - 12.0f)
        stick.start (rate, stickHz, stickQ, std::min (0.5f * (missing - 3.0f), maxStickDb));
}

void TomBalance::judgeNote (float quietest)
{
    // удар тома: выросли и тело, и щелчок палочки
    const bool drum = bodyPeak > quietest && bodyPeak > 2.0f * bodyBefore && stickPeak > 4.0f * stickBefore;
    if (pitch.hz <= 0.0f || ! drum)
        return;

    note = pitch.hz;
    hits[next] = current;
    next = (next + 1) % hits.size();
    count = std::min (count + 1, hits.size());
    if (! automatic)
        return;

    // от 150 Гц - тело, до 100 Гц - обертон, между ними поровну с плавным переходом
    bodyWeight = smooth ((static_cast<double> (note) - 100.0) / 50.0);
    if (bodyWeight > 0.0f)
        body.start (rate, note, 1.2, bodyWeight);
    if (bodyWeight < 1.0f)
    {
        overtone.start (rate, 2.0 * static_cast<double> (note), 1.6, (1.0f - bodyWeight) * 2.5f / 1.5f);
        // своего обертона почти нет - создаётся вторая гармоника
        harmonic = (1.0f - bodyWeight) * std::clamp ((-32.0f - pitch.overtoneDb) / 8.0f, 0.0f, 1.0f);
        if (harmonic > 0.0f)
        {
            noteBand.set (Shape::bandPass, rate, note, 1.6, 0.0, 0);
            harmonicBand.set (Shape::bandPass, rate, 2.0 * static_cast<double> (note), 1.6, 0.0, 0);
            noteBand.reset();
            harmonicBand.reset();
            notePower = {};
        }
    }
}

void TomBalance::judgeTail()
{
    if (! automatic)
    {
        tail.start (rate, lowHz, lowQ, maxTailDb);
        return;
    }

    if (note <= 0.0f || note >= 125.0f)
        return;
    // сколько децибел спада не хватает до естественных 6
    const float missing = 6.0f - (toDb (early) - toDb (late));
    const float weight = 1.0f - smooth ((static_cast<double> (note) - 100.0) / 25.0);
    if (missing > 0.0f)
        tail.start (rate, note, 1.0, 1.5f * missing * weight);
}

void TomBalance::listen (const float* key, float keyGain, int channels, bool onset)
{
    float bodyNow = 0.0f, stickNow = 0.0f, lowNow = 0.0f;
    for (int c = 0; c < channels; ++c)
    {
        const auto i = static_cast<size_t> (c);
        const float b = bodyBand.process (i, key[c]);
        const float s = stickBand.process (i, key[c]);
        const float l = lowBand.process (i, key[c]);
        bodyNow += b * b;
        stickNow += s * s;
        lowNow += l * l;
    }
    bodyPower += (bodyNow - bodyPower) * powerStep;
    stickPower += (stickNow - stickPower) * powerStep;

    if (onset)
    {
        // самое старое из четырёх значений: 3-4 мс до удара
        bodyBefore = bodyPast[pastAt];
        stickBefore = stickPast[pastAt];
        bodyPeak = stickPeak = 0.0f;
        bodyEnergy = stickEnergy = early = late = 0.0;
        note = 0.0f;
        now = 0;
        pitch.start();
    }
    if (++tick >= millisecond)
    {
        tick = 0;
        bodyPast[pastAt] = bodyPower;
        stickPast[pastAt] = stickPower;
        pastAt = (pastAt + 1) % bodyPast.size();
    }

    const bool heard = pitch.process (key, channels);
    if (now < 0)
        return;

    const auto at = [&] (double ms) { return static_cast<int> (rate * ms / 1000.0); };
    if (now < at (24))
    {
        bodyPeak = std::max (bodyPeak, bodyPower);
        stickPeak = std::max (stickPeak, stickPower);
    }
    if (now < at (6))
    {
        bodyEnergy += static_cast<double> (bodyNow);
        stickEnergy += static_cast<double> (stickNow);
    }
    else if (now == at (6))
        judgeStick();
    if (now >= at (50) && now < at (90))
        early += static_cast<double> (lowNow);
    else if (now >= at (125) && now < at (165))
        late += static_cast<double> (lowNow);
    if (heard)
        judgeNote (activePower / (keyGain * keyGain));

    if (++now > at (165))
    {
        judgeTail();
        now = -1;
    }
}

void TomBalance::process (const float* key, float keyGain, float* frame, int channels, bool onset, double sinceHit)
{
    if (onset)
    {
        for (auto* lift : { &body, &overtone, &tail, &stick })
        {
            lift->fromDb = lift->nowDb;
            lift->peakDb = 0.0f;
        }
        harmonic = 0.0f;
        sinceOnset = 0;
    }
    listen (key, keyGain, channels, onset);

    const float support = depth.next(), limit = hum.next(), room = stickRoom.next(), part = share.next();
    if (! body.on && ! overtone.on && ! tail.on && ! stick.on)
        return;

    const float leaving = sinceOnset < release ? 1.0f - smooth (static_cast<double> (++sinceOnset) / release) : 0.0f;
    const auto lift = [&] (Lift& one, float db) {
        if (! one.on)
            return;
        db += one.fromDb * leaving;
        if (db == 0.0f && one.peakDb == 0.0f)
        {
            one.on = false;
            one.nowDb = 0.0f;
            return;
        }
        one.process (frame, channels, db);
    };

    const float bodyShape = smooth ((sinceHit - 50.0) / 15.0) * (1.0f - smooth ((sinceHit - 140.0) / 40.0));
    const float stickShape = smooth ((sinceHit - 6.0) / 4.0) * (1.0f - smooth ((sinceHit - 18.0) / 6.0));

    lift (stick, std::min (stick.peakDb, room) * stickShape * part);

    // гармоника берётся из ноты до поддержки; уровень следует за уровнем ноты, а не за её квадратом
    std::array<float, 2> added {};
    if (harmonic > 0.0f && bodyShape > 0.0f)
        for (int c = 0; c < channels; ++c)
        {
            const auto i = static_cast<size_t> (c);
            const float b = noteBand.process (i, frame[c]);
            notePower[i] += (b * b - notePower[i]) * notePowerStep;
            const float loud = std::sqrt (2.0f * notePower[i]) + 1.0e-6f;
            added[i] = harmonicBand.process (i, 0.18f * b * b / loud) * harmonic * bodyShape * part * std::min (support / 1.5f, 3.5f);
        }

    lift (body, std::min (body.peakDb * support, maxEqDb) * bodyShape * part);
    lift (overtone, std::min (overtone.peakDb * support, maxEqDb) * bodyShape * part);
    lift (tail, -std::min (tail.peakDb, limit) * smooth ((sinceHit - 180.0) / 50.0));
    for (int c = 0; c < channels; ++c)
        frame[c] += added[static_cast<size_t> (c)];
}

} // namespace drumit
