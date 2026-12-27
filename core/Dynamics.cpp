#include "Dynamics.h"

#include <cmath>

namespace drumit
{

namespace
{
constexpr float activePower = 1.0e-5f; // -50 dBFS
constexpr float kneeDb = 6.0f;

float onePole (double ms, double sampleRate)
{
    return static_cast<float> (1.0 - std::exp (-1000.0 / (ms * sampleRate)));
}

float toGain (float db) { return db == 0.0f ? 1.0f : std::exp (db * 0.11512925f); }
float powerToDb (float power) { return 10.0f * std::log10 (std::max (power, 1.0e-12f)); }
float smooth (double x)
{
    const auto t = static_cast<float> (std::clamp (x, 0.0, 1.0));
    return t * t * (3.0f - 2.0f * t);
}

// пределы раздела 4
constexpr float maxAttackDb = 5.0f, minAttackDb = -10.0f, maxTailDb = 4.0f, minTailDb = -10.0f;

struct ModeDynamics
{
    int attackMacro = -1, tailMacro = -1;
    Range3 attack {}, tail {};
    Transient::Zones zones {};
    std::array<float, 3> attackCharacter {}, tailCharacter {};
    std::array<Compressor::Setup, 3> main {}; // по характерам; предел 0 - компрессора нет
    std::array<float, 3> saturation {};       // доля по характерам
};

const ModeDynamics& dynamicsOf (Mode mode)
{
    static const std::array<ModeDynamics, 9> table = [] {
        std::array<ModeDynamics, 9> t {};
        const auto all = [] (Compressor::Setup s) { return std::array { s, s, s }; };

        // Punch, Tight
        t[1] = { 1, 3, { -1, 1.5f, 4 }, { 1, -1, -5 }, { 22, 65, 160, 400 }, { 0, 0, 1.5f }, { 0, 1.5f, 0.5f },
                 { { { -18, 2.5f, 24, 85, 0, 3 }, { -18, 2.5f, 30, 110, 0, 3 }, { -18, 4, 28, 70, 0, 4.5f } } }, { 0.08f, 0.14f, 0.18f } };
        // Attack, Sustain
        t[2] = { 1, 4, { -1.5f, 1, 3 }, { -5, 0, 4 }, { 18, 18, 50, 250 }, { 0, 0, 0.5f }, { -3.5f, 0, 2.5f },
                 { { { -18, 2, 15, 80, 0, 2.5f }, { -18, 2, 18, 105, 0, 3 }, { -18, 3, 22, 140, 0, 4 } } }, { 0.05f, 0.07f, 0.12f } };
        // Softness, Wash
        t[3] = { 1, 2, { 0, -1.5f, -3 }, { -2, 0, 2.5f }, { 9, 20, 35, 105 }, {}, {}, {} };
        // Attack, Sustain
        t[4] = { 1, 2, { -1, 1.5f, 3.5f }, { -3, 0.5f, 2 }, { 24, 45, 70, 180 }, {}, {},
                 all ({ -18, 2, 26, 115, 65, 2.5f }) };
        // Size
        t[6] = { -1, 1, {}, { -3, 0, 2.5f }, { 0, 85, 130, 380 }, {}, {}, {} };
        t[7] = { 1, -1, { -3, 0, 2.5f }, {}, { 14, 0, 0, 0 }, {}, {}, all ({ -18, 1.5f, 15, 70, 0, 1.5f }), { 0.04f, 0.04f, 0.04f } };
        t[8].main = all ({ -18, 1.6f, 28, 105, 85, 0 });
        return t;
    }();
    return table[static_cast<size_t> (mode)];
}
} // namespace

// ---------------------------------------------------------------------------------------------

void OnsetDetector::prepare (double sampleRate)
{
    topFilter.set (Shape::highPass, sampleRate, 2000.0, 0.7, 0.0, 0);
    binLength = std::max (1, static_cast<int> (sampleRate * 0.001));
    apart = static_cast<int> (sampleRate * 0.010); // ближе 10 мс - один удар
    forget = 1.0f - onePole (4000.0, sampleRate);
    topStep = onePole (0.5, sampleRate);
    reset();
}

void OnsetDetector::reset()
{
    whole = {};
    top = {};
    topFilter.reset();
    bin = 0;
    inBin = 0;
    since = apart;
    loudest = topLoudest = topLevel = 0.0f;
}

void OnsetDetector::Recent::start (size_t next)
{
    // 12 мс до текущего отрезка: дольше полупериода 42 Гц, поэтому волна баса не похожа на удары
    past = *std::max_element (bins.begin(), bins.end());
    bins[next] = 0.0f;
}

bool OnsetDetector::process (const float* frame, int channels)
{
    float peak = 0.0f, topPeak = 0.0f;
    for (int c = 0; c < channels; ++c)
    {
        peak = std::max (peak, std::abs (frame[c]));
        topPeak = std::max (topPeak, std::abs (topFilter.process (static_cast<size_t> (c), frame[c])));
    }

    topLevel += (topPeak - topLevel) * topStep;

    if (++inBin >= binLength)
    {
        inBin = 0;
        bin = (bin + 1) % whole.bins.size();
        whole.start (bin);
        top.start (bin);
    }
    whole.add (peak, bin);
    top.add (topLevel, bin);
    loudest = std::max (loudest * forget, peak);
    topLoudest = std::max (topLoudest * forget, topLevel);

    if (since < apart)
    {
        ++since;
        return false;
    }

    // тише -50 dBFS, на 28 дБ тише недавних ударов или щелчок на 20 дБ тише недавних - наводка
    const bool body = peak > std::max ({ 0.00316f, 0.04f * loudest, 2.0f * whole.past });
    const bool click = topLevel > std::max ({ 0.00158f, 0.1f * topLoudest, 1.5f * top.past, 0.02f * whole.past });
    if (! body && ! click)
        return false;

    since = 0;
    return true;
}

// ---------------------------------------------------------------------------------------------

void Transient::prepare (double sampleRate)
{
    rate = sampleRate;
    attackDb.prepare (sampleRate);
    tailDb.prepare (sampleRate);
    reset();
}

void Transient::reset()
{
    idle = true;
    wait = -1;
    attack = tail = 1.0f;
    fromAttack = fromTail = lastAttack = lastTail = 0.0f;
}

void Transient::set (const Zones& newZones, float newAttack, float newTail, int lookahead, bool snap)
{
    zones = newZones;
    // подход к атаке занимает 2 мс или всё опережение, если оно меньше
    approach = std::max (1, std::min (static_cast<int> (rate * 0.002), lookahead));
    // детектор замечает удар примерно через 0,3 мс после начала
    const int lead = std::max (0, lookahead - static_cast<int> (rate * 0.0003));
    hold = std::max (0, lead - approach);
    before = 1000.0 * (lead - hold) / rate;
    snap ? attackDb.snap (newAttack) : attackDb.set (newAttack);
    snap ? tailDb.snap (newTail) : tailDb.set (newTail);
}

void Transient::next (bool onset)
{
    if (onset)
        wait = hold;

    const float a = attackDb.next();
    const float t = tailDb.next();

    if (wait >= 0 && wait-- == 0)
    {
        fromAttack = lastAttack;
        fromTail = lastTail;
        since = 0;
        now = -before;
        idle = false;
    }

    if (idle)
        return;

    // форма зон, 0...1
    const float attackShape = zones.attackEnd <= 0.0
                                  ? 0.0f
                                  : 1.0f - smooth ((now - 0.6 * zones.attackEnd) / (0.4 * zones.attackEnd));
    float tailShape = 0.0f;
    if (zones.tailFull > 0.0)
    {
        tailShape = smooth ((now - zones.tailStart) / (zones.tailFull - zones.tailStart));
        if (t > 0.0f)
            tailShape *= 1.0f - smooth ((now - zones.tailEnd) / zones.tailEnd);
    }

    lastAttack = a * attackShape;
    lastTail = t * tailShape;

    if (since < approach)
    {
        const float x = smooth (static_cast<double> (++since) / approach);
        lastAttack = fromAttack + (lastAttack - fromAttack) * x;
        lastTail = fromTail + (lastTail - fromTail) * x;
    }

    attack = toGain (lastAttack);
    tail = toGain (lastTail);
    now += 1000.0 / rate;
}

// ---------------------------------------------------------------------------------------------

void Compressor::prepare (double sampleRate)
{
    rate = sampleRate;
    powerStep = onePole (10.0, sampleRate);
    averageStep = onePole (1000.0, sampleRate);
    started = false;
    reset();
}

// средний уровень и порог при скачке транспорта сохраняются: круги цикла звучат одинаково
void Compressor::reset()
{
    keyCut.reset();
    power = {};
    gainDb = 0.0f;
    active = false;
}

void Compressor::set (const Setup& newSetup)
{
    if (! started || setup.thresholdDb != newSetup.thresholdDb)
    {
        thresholdDb = newSetup.thresholdDb;
        meanPower = std::pow (10.0f, thresholdDb / 10.0f);
        average = 0.0f;
        started = true;
    }
    if (setup.keyCutHz != newSetup.keyCutHz && newSetup.keyCutHz > 0.0)
        keyCut.set (Shape::highPass, rate, newSetup.keyCutHz, 0.7, 0.0, 0);

    setup = newSetup;
    rise = onePole (setup.attackMs, rate);
    fall = onePole (setup.releaseMs, rate);
}

void Compressor::adapt (int samples)
{
    if (! active)
        return;

    const auto step = static_cast<float> (samples / rate);
    meanPower += (std::max (power[0], power[1]) - meanPower) * std::min (1.0f, step / 3.0f);

    // порог основного компрессора держится у среднего уровня, параллельного - на 6 дБ ниже
    const float below = -18.0f - setup.thresholdDb;
    const float wanted = std::clamp (powerToDb (meanPower) - below, setup.thresholdDb - 3.0f, setup.thresholdDb + 3.0f);
    thresholdDb += std::clamp (wanted - thresholdDb, -step, step);
}

float Compressor::process (const float* frame, int channels)
{
    for (int c = 0; c < channels; ++c)
    {
        const auto i = static_cast<size_t> (c);
        const float x = setup.keyCutHz > 0.0 ? keyCut.process (i, frame[c]) : frame[c];
        power[i] += (x * x - power[i]) * powerStep;
    }

    const float loudest = channels == 2 ? std::max (power[0], power[1]) : power[0];
    active = loudest > activePower;

    float wanted = 0.0f;
    if (setup.limitDb > 0.0f && active)
    {
        const float over = powerToDb (loudest) - thresholdDb;
        const float slope = 1.0f - 1.0f / setup.ratio;
        if (over >= kneeDb * 0.5f)
            wanted = over * slope;
        else if (over > -kneeDb * 0.5f)
            wanted = slope * (over + kneeDb * 0.5f) * (over + kneeDb * 0.5f) / (2.0f * kneeDb);
        wanted = std::min (wanted, setup.limitDb);
    }

    gainDb += (wanted - gainDb) * (wanted > gainDb ? rise : fall);
    if (wanted <= 0.0f && gainDb < 1.0e-4f)
        gainDb = 0.0f;
    if (active)
        average += (gainDb - average) * averageStep;

    return toGain (std::min (average, setup.makeupDb) - gainDb);
}

// ---------------------------------------------------------------------------------------------

void Dynamics::prepare (double sampleRate)
{
    rate = sampleRate;
    onsets.prepare (sampleRate);
    transient.prepare (sampleRate);
    main.prepare (sampleRate);
    parallel.prepare (sampleRate);
    share.prepare (sampleRate);
    reset();
}

void Dynamics::reset()
{
    onsets.reset();
    transient.reset();
    main.reset();
    parallel.reset();
    topSplit.reset();
    parallelTop.reset();
    sinceHit = lastInterval = static_cast<int> (rate);
    dense = false;
    fresh = true;
}

void Dynamics::update (const Settings& settings, int lookahead, int controlStep)
{
    const bool restart = fresh || mode != settings.mode;
    if (restart)
    {
        if (mode != settings.mode)
            reset();
        mode = settings.mode;
        topSplit.set (Shape::highPass, rate, 3000.0, 0.7, 0.0, 0);
        parallelTop.set (Shape::lowPass, rate, 7500.0, 0.7, 0.0, 0);
    }
    fresh = false;

    const auto& d = dynamicsOf (mode);
    const auto character = static_cast<size_t> (settings.character);
    const float amount = settings.amount;
    const auto knob = [&] (int index) { return settings.macros[static_cast<size_t> (index)]; };

    // атака и хвост
    const float attackDb = d.attackMacro < 0 ? 0.0f
                                             : law::transient.apply (d.attack.at (knob (d.attackMacro)) + d.attackCharacter[character],
                                                                     amount, minAttackDb, maxAttackDb);
    float tailDb = d.tailMacro < 0 ? 0.0f
                                   : law::transient.apply (d.tail.at (knob (d.tailMacro)) + d.tailCharacter[character],
                                                           amount, minTailDb, maxTailDb);
    topOnly = mode == Mode::hiHat;
    if (topOnly && dense)
        tailDb = std::min (tailDb, 1.0f);
    transient.set (d.zones, attackDb, tailDb, lookahead, restart);

    // основной компрессор: от Amount зависит предел подавления
    auto setup = d.main[character];
    float highest = setup.limitDb * law::compression.k[4];
    if (mode == Mode::drumBus)
    {
        // Glue задаёт предел, Punch - атаку
        setup.limitDb = Range3 { 0, 1.2f, 3 }.at (knob (0));
        setup.attackMs = Range3 { 8, 28, 45 }.at (knob (1));
        highest = 4.5f;
    }
    setup.limitDb = law::compression.apply (setup.limitDb, amount, 0.0f, highest);
    main.set (setup);
    main.adapt (controlStep);

    // параллельная ветвь: от Amount зависит только доля
    float part = 0.0f;
    if (mode == Mode::room)
    {
        part = law::blend.apply (Range3 { 0, 0.12f, 0.40f }.at (knob (0)), amount, 0.0f, 0.55f);
        parallel.set ({ -24, 6, 14, 150, 90, 10, 4 });
    }
    else if (mode == Mode::drumBus)
    {
        part = law::blend.apply (Range3 { 0, 0.06f, 0.25f }.at (knob (2)), amount, 0.0f, 0.35f);
        parallel.set ({ -24, 5, 12, 90, 100, 8, 3 });
    }
    parallel.adapt (controlStep);
    restart ? share.snap (part) : share.set (part);
}

float Dynamics::saturation (const Settings& settings)
{
    // у Drum Bus долю задаёт ручка Color
    const float part = settings.mode == Mode::drumBus
                           ? Range3 { 0, 0.04f, 0.14f }.at (settings.macros[3])
                           : dynamicsOf (settings.mode).saturation[static_cast<size_t> (settings.character)];
    return law::blend.apply (part, settings.amount, 0.0f, 1.0f);
}

void Dynamics::trackIntervals (bool onset)
{
    const auto limit = static_cast<int> (rate);
    if (sinceHit < limit)
        ++sinceHit;

    if (onset)
    {
        const auto quick = static_cast<int> (rate * 0.125);
        if (sinceHit < quick && lastInterval < quick)
            dense = true;
        else if (sinceHit > static_cast<int> (rate * 0.150))
            dense = false;
        lastInterval = sinceHit;
        sinceHit = 0;
    }
}

void Dynamics::process (const float* key, float* frame, int channels)
{
    const bool onset = onsets.process (key, channels);
    trackIntervals (onset);
    transient.next (onset);

    for (int c = 0; c < channels; ++c)
    {
        float& x = frame[c];
        if (topOnly)
            x += (transient.attack - 1.0f) * topSplit.process (static_cast<size_t> (c), x);
        else
            x *= transient.attack;
        x *= transient.tail;
    }

    const float gain = main.process (frame, channels);
    for (int c = 0; c < channels; ++c)
        frame[c] *= gain;

    const float part = share.next();
    if (part > 0.0f || share.moving())
    {
        const float squeezed = parallel.process (frame, channels);
        for (int c = 0; c < channels; ++c)
        {
            float wet = frame[c] * squeezed;
            if (mode == Mode::room)
                wet = parallelTop.process (static_cast<size_t> (c), wet);
            frame[c] += (wet - frame[c]) * part;
        }
    }
}

} // namespace drumit
