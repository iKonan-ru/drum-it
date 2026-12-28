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

// найденный звон рабочего: узко, предел по характерам Tight, Punch, Big
constexpr std::array<float, 3> ringLimit { 8.0f, 7.0f, 5.0f };
constexpr double ringQ = 5.0;
constexpr float ringAllowedDb = -20.0f;

float toGain (float db) { return db == 0.0f ? 1.0f : std::exp (db * 0.11512925f); }
float powerToDb (float power) { return 10.0f * std::log10 (std::max (power, 1.0e-12f)); }
float smooth (double x)
{
    const auto t = static_cast<float> (std::clamp (x, 0.0, 1.0));
    return t * t * (3.0f - 2.0f * t);
}

// пределы раздела 4
constexpr float maxAttackDb = 12.0f, minAttackDb = -18.0f, maxTailDb = 12.0f, minTailDb = -24.0f, maxClickDb = 15.0f, maxEqDb = 15.0f;

struct ModeDynamics
{
    int attackMacro = -1, tailMacro = -1;
    Range3 attack {}, tail {};
    Transient::Zones zones {};
    std::array<float, 3> attackCharacter {}, tailCharacter {};
    int clickMacro = -1; // щелчок в начале удара: Kick, Snare, Toms
    Range3 click {};
    std::array<float, 3> clickCharacter {};
    std::array<Compressor::Setup, 3> main {}; // по характерам; предел 0 - компрессора нет
    std::array<float, 3> saturation {};       // доля по характерам
    std::array<DynamicBand::Setup, 2> bands {};
    std::array<std::array<float, 3>, 2> bandLimit {}; // предел по характерам, дБ
    double bandsFrom = 0.0;                           // мс от начала удара
};

const ModeDynamics& dynamicsOf (Mode mode)
{
    static const std::array<ModeDynamics, 9> table = [] {
        std::array<ModeDynamics, 9> t {};
        const auto all = [] (Compressor::Setup s) { return std::array { s, s, s }; };

        // Punch, Tight, Click
        t[1] = { 1, 3, { -4, 2, 9 }, { 5, -9, -14 }, { 22, 65, 160, 400, 10 }, { 0, 0, 2.5f }, { 0, 3, 1 },
                 2, { -4, 8, 12 }, { 0, -4, 2.5f },
                 { { { -18, 4, 22, 85, 0, 5 }, { -18, 4, 28, 110, 0, 5 }, { -18, 6, 26, 70, 0, 8 } } }, { 0.2f, 0.35f, 0.5f } };
        // Attack, Sustain; Attack ведёт и щелчок
        t[2] = { 1, 4, { -4, 1, 8 }, { -12, 2, 9 }, { 18, 18, 50, 250, 10 }, { 0, 0, 1 }, { -5, 0, 3.5f },
                 1, { -4, 7, 12 }, { 0, 0, 1 },
                 { { { -18, 3, 13, 80, 0, 4 }, { -18, 4, 16, 105, 0, 5 }, { -18, 5, 20, 140, 0, 7 } } }, { 0.15f, 0.22f, 0.4f } };
        // Softness, Wash
        t[3] = { 1, 2, { 0, -2.5f, -8 }, { -8, 0, 8 }, { 9, 20, 35, 105 }, {}, {}, {} };
        // Attack, Sustain; Attack ведёт и щелчок палочки
        t[4] = { 1, 2, { -4, 1, 9 }, { -9, 1, 8 }, { 24, 45, 70, 180, 10 }, {}, {}, 1, { -4, 7, 12 }, {},
                 all ({ -18, 4, 24, 115, 65, 5 }) };
        // Size
        t[6] = { -1, 1, {}, { -10, 0, 8 }, { 0, 85, 130, 380 }, {}, {}, {} };
        t[7] = { 1, -1, { -8, 1, 8 }, {}, { 14, 0, 0, 0 }, {}, {}, -1, {}, {}, all ({ -18, 3, 13, 70, 0, 4 }), { 0.15f, 0.15f, 0.15f } };
        // порог ниже, чем у отдельных барабанов: микс между ударами намного тише самих ударов
        // Punch
        t[8] = { 1, -1, { -7, 1, 8 }, {}, { 22, 0, 0, 0 }, {}, {}, {}, {} };
        t[8].main = all ({ -26, 4, 28, 105, 85, 0 });

        const auto band = [&] (size_t mode, size_t i, DynamicBand::Setup b, std::array<float, 3> limit) {
            t[mode].bands[i] = b;
            t[mode].bandLimit[i] = limit;
        };
        band (1, 0, { 260, 1.3 }, { 5, 2.5f, 6 });
        band (2, 0, { 720, 2.2 }, { 5, 4, 3 });
        t[2].bandsFrom = 18.0; // звон, а не сам удар
        band (3, 0, { 7200, 1.1, 0.7, 48, 0, true }, {});
        band (4, 0, { 360, 1.1 }, { 4, 4, 4 });
        band (5, 0, { 4300, 1.8, 2, 75, 0, true, 0.5f, 1.2f }, {});
        band (5, 1, { 8500, 1.1, 1, 100, 0, true, 0.5f, 1.2f }, {});
        band (6, 0, { 6800, 1.2, 5, 90, 0, true }, { 3, 3, 3 });
        band (7, 0, { 3100, 1.2, 1.5, 65 }, { 3, 3, 3 });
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

bool OnsetDetector::process (const float* frame, int channels, float quietest)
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

    // тише порога, на 28 дБ тише недавних ударов или щелчок на 20 дБ тише недавних - наводка
    const bool body = peak > std::max ({ quietest, 0.04f * loudest, 2.0f * whole.past });
    const bool click = topLevel > std::max ({ 0.5f * quietest, 0.1f * topLoudest, 1.5f * top.past, 0.02f * whole.past });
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
    clickDb.prepare (sampleRate);
    reset();
}

void Transient::reset()
{
    idle = true;
    wait = -1;
    attack = tail = click = 1.0f;
    fromAttack = fromTail = fromClick = lastAttack = lastTail = lastClick = 0.0f;
}

void Transient::set (const Zones& newZones, float newAttack, float newTail, float newClick, int lookahead, bool snap)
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
    snap ? clickDb.snap (newClick) : clickDb.set (newClick);
}

void Transient::next (bool onset)
{
    if (onset)
        wait = hold;

    const float a = attackDb.next();
    const float t = tailDb.next();
    const float c = clickDb.next();

    if (wait >= 0 && wait-- == 0)
    {
        fromAttack = lastAttack;
        fromTail = lastTail;
        fromClick = lastClick;
        since = 0;
        now = -before;
        idle = false;
    }

    if (idle)
        return;

    // форма зон, 0...1
    const auto start = [this] (double end) { return end <= 0.0 ? 0.0f : 1.0f - smooth ((now - 0.6 * end) / (0.4 * end)); };
    float tailShape = 0.0f;
    if (zones.tailFull > 0.0)
    {
        tailShape = smooth ((now - zones.tailStart) / (zones.tailFull - zones.tailStart));
        if (t > 0.0f)
            tailShape *= 1.0f - smooth ((now - zones.tailEnd) / zones.tailEnd);
    }

    lastAttack = a * start (zones.attackEnd);
    lastTail = t * tailShape;
    lastClick = c * start (zones.clickEnd);

    if (since < approach)
    {
        const float x = smooth (static_cast<double> (++since) / approach);
        lastAttack = fromAttack + (lastAttack - fromAttack) * x;
        lastTail = fromTail + (lastTail - fromTail) * x;
        lastClick = fromClick + (lastClick - fromClick) * x;
    }

    attack = toGain (lastAttack);
    tail = toGain (lastTail);
    click = toGain (lastClick);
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
    kickTone.prepare (sampleRate);
    snareRing.prepare (sampleRate);
    tomBalance.prepare (sampleRate);
    squeeze.prepare (sampleRate);
    main.prepare (sampleRate);
    for (auto& band : bands)
        band.prepare (sampleRate);
    parallel.prepare (sampleRate);
    share.prepare (sampleRate);
    reset();
}

void Dynamics::reset()
{
    onsets.reset();
    transient.reset();
    kickTone.reset();
    snareRing.reset();
    tomBalance.reset();
    squeeze.reset();
    main.reset();
    for (auto& band : bands)
        band.reset();
    parallel.reset();
    topSplit.reset();
    clickSplit.reset();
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
        {
            reset();
            tomBalance.forget();
            for (auto& band : bands)
                band.restart();
        }
        mode = settings.mode;
        // у бочки Punch поднимает удар, а верхом выше 800 Гц занимается Click
        mode == Mode::kick ? topSplit.set (Shape::highPass, rate, 800.0, 0.5, 0.0, 0)
                           : topSplit.set (Shape::highPass, rate, 3000.0, 0.7, 0.0, 0);
        clickSplit.set (Shape::highPass, rate, 1500.0, 0.5, 0.0, 0);
        parallelTop.set (Shape::lowPass, rate, 14000.0, 0.7, 0.0, 0);
    }
    fresh = false;

    const auto& d = dynamicsOf (mode);
    const auto character = static_cast<size_t> (settings.character);
    const float amount = settings.amount;
    const auto knob = [&] (int index) { return settings.macros[static_cast<size_t> (index)]; };

    // атака, хвост и щелчок
    const auto [attackShift, tailShift, clickShift] = shifts (settings);
    const float attackDb = attackShift.db;
    float tailDb = tailShift.db;
    topOnly = mode == Mode::hiHat;
    if (topOnly && dense)
        tailDb = std::min (tailDb, 3.0f);
    transient.set (d.zones, attackDb, tailDb, clickShift.db, lookahead, restart);

    if (mode == Mode::kick)
        kickTone.update (settings.adaptiveEq, controlStep, restart);
    else if (mode == Mode::toms)
        tomBalance.update (settings, attackDb, restart);

    // динамический EQ; у хэта и оверхедов предел задают Softness и Smooth
    std::array<float, 2> limits { d.bandLimit[0][character], d.bandLimit[1][character] };
    if (mode == Mode::hiHat)
        limits[0] = Range3 { 0, 4, 10 }.at (knob (1));
    else if (mode == Mode::overheads)
        limits = { Range3 { 0, 4, 9 }.at (knob (1)), Range3 { 0, 3, 8 }.at (knob (1)) };
    // пока звон рабочего не найден, работает широкая полоса на обычном для него месте
    const auto& rings = snareRing.found();
    const bool ringing = mode == Mode::snare && (rings[0] > 0.0f || rings[1] > 0.0f);
    if (ringing)
        for (size_t i = 0; i < limits.size(); ++i)
            limits[i] = rings[i] > 0.0f ? ringLimit[character] : 0.0f;
    for (auto& limit : limits)
        limit = law::eq.apply (limit, amount, 0.0f, maxEqDb);

    // вместе не глубже: Softness с атакой верха - 14 дБ, две полосы оверхедов - 18 дБ
    if (mode == Mode::hiHat)
        limits[0] = std::min (limits[0], std::max (0.0f, 14.0f + attackDb));
    else if (mode == Mode::overheads && limits[0] + limits[1] > 18.0f)
    {
        const float scale = 18.0f / (limits[0] + limits[1]);
        limits[0] *= scale;
        limits[1] *= scale;
    }
    for (size_t i = 0; i < bands.size(); ++i)
    {
        auto bandSetup = d.bands[i];
        bandSetup.limitDb = limits[i];
        if (mode == Mode::kick && i == 0)
            bandSetup.hz = kickTone.mudHz();
        // частота меняется только в конце хвоста: там перестройка не слышна
        if (ringing && rings[i] > 0.0f)
        {
            bandSetup.hz = static_cast<double> (rings[i]);
            bandSetup.q = ringQ;
            bandSetup.allowedDb = ringAllowedDb;
            bandSetup.tailOnly = true;
        }
        bands[i].set (bandSetup);
    }
    bandsFrom = d.bandsFrom;

    // основной компрессор: от Amount зависит предел подавления
    auto setup = d.main[character];
    float highest = setup.limitDb * law::compression.k[4];
    if (mode == Mode::drumBus)
    {
        // Glue задаёт предел, Punch - атаку
        setup.limitDb = Range3 { 0, 1, 7 }.at (knob (0));
        setup.attackMs = Range3 { 8, 28, 45 }.at (knob (1));
        highest = 10.0f;
    }
    setup.limitDb = law::compression.apply (setup.limitDb, amount, 0.0f, highest);
    main.set (setup);
    main.adapt (controlStep);

    // параллельная ветвь: от Amount зависит только доля
    float part = 0.0f;
    if (mode == Mode::room)
    {
        part = law::blend.apply (Range3 { 0, 0.35f, 0.8f }.at (knob (0)), amount, 0.0f, 1.0f);
        // отпускает быстро, чтобы хвост комнаты поднимался между ударами
        parallel.set ({ -34, 6, 8, 60, 90, 18, 12 });
    }
    else if (mode == Mode::drumBus)
    {
        part = law::blend.apply (Range3 { 0, 0.05f, 0.6f }.at (knob (2)), amount, 0.0f, 0.9f);
        // бочка ветвью почти не управляет: иначе хэт дышал бы вслед за ней
        parallel.set ({ -34, 5, 12, 90, 300, 18, 10 });
    }
    parallel.adapt (controlStep);

    // многополосное сжатие ведёт сам Amount, а в комнате и на шине - ещё и ручка плотности
    const int densityMacro = mode == Mode::room ? 0 : mode == Mode::drumBus ? 2 : -1;
    // на шине до середины ручки - слабо: иначе хвосты поднимаются второй раз после каналов
    const Range3 density { 0, mode == Mode::drumBus ? 0.15f : 0.45f, 0.8f };
    const float depth = densityMacro < 0 ? 0.5f : density.at (knob (densityMacro));
    squeeze.set (mode, law::blend.apply (depth, amount, 0.0f, 1.0f), restart);
    restart ? share.snap (part) : share.set (part);
}

std::array<Dynamics::Shift, 3> Dynamics::shifts (const Settings& settings)
{
    const auto& d = dynamicsOf (settings.mode);
    const auto character = static_cast<size_t> (settings.character);
    const auto db = [&] (int macro, const Range3& range, float extra, float lowest, float highest) {
        return macro < 0 ? 0.0f
                         : law::transient.apply (range.at (settings.macros[static_cast<size_t> (macro)]) + extra,
                                                 settings.amount, lowest, highest);
    };
    return { Shift { d.attackMacro, db (d.attackMacro, d.attack, d.attackCharacter[character], minAttackDb, maxAttackDb),
                     0.0, d.zones.attackEnd },
             Shift { d.tailMacro, db (d.tailMacro, d.tail, d.tailCharacter[character], minTailDb, maxTailDb),
                     d.zones.tailStart, 2.0 * d.zones.tailEnd },
             Shift { d.clickMacro, db (d.clickMacro, d.click, d.clickCharacter[character], minAttackDb, maxClickDb),
                     0.0, d.zones.clickEnd } };
}

float Dynamics::reduction() const
{
    const bool compressor = mode == Mode::drumBus || dynamicsOf (mode).main[0].limitDb > 0.0f;
    return std::max (squeeze.reduction(), compressor ? main.reduction() : std::max (bands[0].reduction(), bands[1].reduction()));
}

float Dynamics::saturation (const Settings& settings)
{
    // у Drum Bus долю задаёт ручка Color
    const float part = settings.mode == Mode::drumBus
                           ? Range3 { 0, 0.25f, 0.8f }.at (settings.macros[3])
                           : dynamicsOf (settings.mode).saturation[static_cast<size_t> (settings.character)];
    return law::blend.apply (part, settings.amount, 0.0f, 1.0f);
}

void Dynamics::trackIntervals()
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

void Dynamics::process (const float* key, float* frame, int channels, float keyGain, bool levelUnknown)
{
    // детектор, нота и звон ищутся в дорожке до выравнивания: на первом ударе оно меняется скачком
    std::array<float, 2> track {};
    for (int c = 0; c < channels; ++c)
        track[static_cast<size_t> (c)] = key[c] / keyGain;
    onset = onsets.process (track.data(), channels, (levelUnknown ? 0.000316f : 0.00316f) / keyGain);
    trackIntervals();
    transient.next (onset);
    if (mode == Mode::kick)
        kickTone.process (track.data(), channels, onset);
    else if (mode == Mode::snare)
        snareRing.process (track.data(), keyGain, channels, onset);

    // у хэта сначала смягчается верх атаки, у остальных полоса слушает нетронутый сигнал
    if (topOnly)
        for (int c = 0; c < channels; ++c)
            frame[c] += (transient.attack - 1.0f) * topSplit.process (static_cast<size_t> (c), frame[c]);

    const bool allowed = transient.sinceHit() >= bandsFrom;
    for (auto& band : bands)
        band.process (frame, channels, allowed);
    // до атаки и хвоста: ручки управляют уже сжатым звуком
    squeeze.process (key, frame, channels);

    if (mode == Mode::toms)
    {
        for (int c = 0; c < channels; ++c)
            frame[c] *= transient.attack;
        tomBalance.process (track.data(), keyGain, frame, channels, onset, transient.sinceHit());
        for (int c = 0; c < channels; ++c)
            frame[c] *= transient.tail;
    }
    else
        for (int c = 0; c < channels; ++c)
        {
            const float body = mode == Mode::kick ? frame[c] - topSplit.process (static_cast<size_t> (c), frame[c]) : frame[c];
            if (! topOnly)
                frame[c] += (transient.attack - 1.0f) * body;
            frame[c] *= transient.tail;
        }

    if (dynamicsOf (mode).clickMacro >= 0)
        for (int c = 0; c < channels; ++c)
            frame[c] += (transient.click - 1.0f) * clickSplit.process (static_cast<size_t> (c), frame[c]);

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
