#include "Graphs.h"

namespace drumit::ui
{

namespace
{
constexpr float hitX = 34.0f, hitWidth = 428.0f, toneX = 522.0f, toneWidth = 402.0f;
constexpr float top = 40.0f, bottom = 162.0f, middle = 101.0f;
constexpr float beforeHitMs = 1.0f;

float atMs (double ms) { return hitX + hitWidth * static_cast<float> (ms / 260.0); }
float atHz (double hz) { return toneX + toneWidth * static_cast<float> (std::log (hz / 20.0) / std::log (1000.0)); }
float atDb (float db) { return middle - juce::jlimit (-17.0f, 17.0f, db) * 3.5f; }
double hzOf (double part) { return 20.0 * std::pow (1000.0, part); }
} // namespace

Graphs::Graphs (Processor& p) : processor (p)
{
    levels.fill (0.0f);
    processor.monitor.read ([] (float, float) {}); // старое не показывать
    processor.monitor.wanted = true;
}

Graphs::~Graphs() { processor.monitor.wanted = false; }

void Graphs::setNodes (std::vector<std::pair<int, std::unique_ptr<Node>>> list)
{
    nodes = std::move (list);
    places.assign (nodes.size(), {});
    for (auto& [macro, node] : nodes)
        addAndMakeVisible (*node);
    // точки сразу на своих местах, не дожидаясь следующего кадра
    toneHz = -1.0f;
    updateTone();
}

void Graphs::setHot (int macro)
{
    if (std::exchange (hot, macro) == macro)
        return;
    for (auto& [index, node] : nodes)
        node->setHot (index == macro);
    repaint();
}

void Graphs::listen()
{
    const double now = processor.getSampleRate();
    if (now <= 0.0)
        return;
    if (! juce::exactlyEqual (now, rate))
    {
        rate = now;
        onsets.prepare (rate);
        const auto length = static_cast<size_t> (juce::nextPowerOfTwo (static_cast<int> (rate * 0.4)));
        input.assign (length, 0.0f);
        output.assign (length, 0.0f);
        mask = length - 1;
        written = 0;
        hitAt = -1;

        const int order = rate < 60000.0 ? 12 : rate < 120000.0 ? 13 : 14;
        transform = std::make_unique<juce::dsp::FFT> (order);
        window.resize (static_cast<size_t> (transform->getSize()));
        juce::dsp::WindowingFunction<float>::fillWindowingTables (window.data(), window.size(),
                                                                  juce::dsp::WindowingFunction<float>::hann, false);
        spectrum.resize (window.size() * 2);
    }
    if (std::exchange (latency, processor.getLatencySamples()) != processor.getLatencySamples())
        hitAt = -1;
    // удар прервала смена частоты или режима: недорисованный не показывать
    if (moving && hitAt < 0 && captured < columns)
        hasHit = moving = false;

    heard = false;
    processor.monitor.read ([&] (float in, float out) {
        input[static_cast<size_t> (written) & mask] = in;
        output[static_cast<size_t> (written) & mask] = out;
        const bool hit = onsets.process (&in, 1);
        if (hit && hitAt < 0)
        {
            hitAt = written;
            startHit();
        }
        ++written;
        heard = true;

        const auto end = hitAt + static_cast<juce::int64> (rate * shownMs / 1000.0) + latency;
        if (hitAt >= 0 && written > end)
        {
            capture();
            hitAt = -1;
        }
    });
    if (hitAt >= 0)
        capture();
}

void Graphs::startHit()
{
    if (hasHit)
        past = fresh;
    fresh.peak = 0.0f;
    captured = 0;
    drawn = sinceStart = 0.0f;
    // громкость соседних ударов обычно похожа: пока пик не прозвучал, масштаб прежний
    shownPeak = past.peak;
    hasHit = moving = true;
}

void Graphs::capture()
{
    const double step = rate * shownMs / 1000.0 / columns;
    const double start = static_cast<double> (hitAt) - rate * static_cast<double> (beforeHitMs) / 1000.0;

    // края столбца - между отсчётами: у всех столбцов одна ширина, и линия не дрожит
    const auto span = [] (const std::vector<float>& from, size_t wrap, double a, double b) {
        const auto sample = [&] (juce::int64 i) { return i < 0 ? 0.0f : from[static_cast<size_t> (i) & wrap]; };
        const auto at = [&] (double place) {
            const auto i = static_cast<juce::int64> (std::floor (place));
            return sample (i) + (sample (i + 1) - sample (i)) * static_cast<float> (place - static_cast<double> (i));
        };
        const float first = at (a), second = at (b);
        Span result { juce::jmin (first, second), juce::jmax (first, second) };
        for (auto i = static_cast<juce::int64> (std::ceil (a)); static_cast<double> (i) < b; ++i)
        {
            result.low = juce::jmin (result.low, sample (i));
            result.high = juce::jmax (result.high, sample (i));
        }
        return result;
    };

    for (; captured < columns; ++captured)
    {
        const double a = start + static_cast<double> (captured) * step, b = a + step;
        if (b + latency + 1.0 >= static_cast<double> (written))
            return;
        fresh.before[captured] = span (input, mask, a, b);
        fresh.after[captured] = span (output, mask, a + latency, b + latency);
        for (const auto* side : { &fresh.before[captured], &fresh.after[captured] })
            fresh.peak = juce::jmax (fresh.peak, side->high, -side->low);
    }
}

void Graphs::advanceHit (float seconds)
{
    if (! moving)
        return;

    // звук приходит порциями по размеру буфера DAW, а линия движется ровно и догоняет, если отстала
    constexpr float perSecond = static_cast<float> (columns / shownMs * 1000.0);
    const float was = drawn, peakWas = shownPeak;
    const float ready = static_cast<float> (captured), late = (ready - drawn) / (0.1f * perSecond);
    drawn = juce::jmin (ready, drawn + seconds * perSecond * (1.0f + late));
    sinceStart += seconds;

    const float wanted = sinceStart < 0.03f ? juce::jmax (fresh.peak, past.peak) : fresh.peak;
    shownPeak = wanted > shownPeak ? wanted : shownPeak + (wanted - shownPeak) * (1.0f - std::exp (-seconds / 0.04f));
    if (captured == columns && drawn >= static_cast<float> (columns) && shownPeak < fresh.peak * 1.002f)
    {
        shownPeak = fresh.peak;
        moving = false;
    }
    // звук остановился посреди удара - рисовать нечего
    if (moving && juce::exactlyEqual (was, drawn) && std::abs (peakWas - shownPeak) < 1.0e-5f && sinceStart > 0.2f)
        return;
    repaint (0, 0, juce::roundToInt (hitX + hitWidth) + 10, getHeight());
}

void Graphs::updateSpectrum (float seconds)
{
    if (transform == nullptr)
        return;

    std::array<float, points> wanted {};
    if (heard)
    {
        const auto size = window.size();
        for (size_t i = 0; i < size; ++i)
            spectrum[i] = window[i] * input[(static_cast<size_t> (written) - size + i) & mask];
        std::fill (spectrum.begin() + static_cast<std::ptrdiff_t> (size), spectrum.end(), 0.0f);
        transform->performFrequencyOnlyForwardTransform (spectrum.data(), true);

        const double binHz = rate / static_cast<double> (size);
        const double half = std::pow (1000.0, 0.5 / (points - 1));
        for (size_t i = 0; i < points; ++i)
        {
            const double hz = hzOf (static_cast<double> (i) / (points - 1));
            const double from = hz / half / binHz, to = juce::jmin (hz * half / binHz, static_cast<double> (size / 2 - 1));
            const auto first = static_cast<size_t> (from);
            const float part = static_cast<float> (from - static_cast<double> (first));
            float level = spectrum[first] + (spectrum[first + 1] - spectrum[first]) * part;
            for (auto k = first + 1; static_cast<double> (k) <= to; ++k)
                level = juce::jmax (level, spectrum[k]);
            // наклон 3 дБ на октаву: верх барабанов не прячется у нижнего края
            const float db = juce::Decibels::gainToDecibels (level * 4.0f / static_cast<float> (size), -120.0f)
                             + 3.0f * static_cast<float> (std::log2 (hz / 1000.0));
            wanted[i] = juce::jlimit (0.0f, 118.0f, (db + 66.0f) * 1.9f);
        }
    }

    bool moved = false;
    for (size_t i = 0; i < points; ++i)
    {
        const float now = levels[i] + (wanted[i] - levels[i]) * (1.0f - std::exp (-seconds / (wanted[i] > levels[i] ? 0.014f : 0.13f)));
        const float next = now < 0.05f ? 0.0f : now;
        moved |= std::abs (next - levels[i]) > 0.02f;
        levels[i] = next;
    }
    if (moved)
        repaint (juce::roundToInt (toneX) - 2, 0, juce::roundToInt (toneWidth) + 6, getHeight());
}

void Graphs::updateTone()
{
    const auto now = processor.settings();
    const float found = now.mode == Mode::kick && now.adaptiveEq ? processor.engine().kickToneHz() : 0.0f;
    if (now == settings && juce::exactlyEqual (found, toneHz))
        return;
    settings = now;
    toneHz = found;

    // те же полосы, что обрабатывают звук
    const double sampleRate = rate > 0.0 ? rate : 48000.0;
    const auto bands = Tone::points (now, KickTone::depthFor (found));
    std::vector<Filter> filters;
    for (const auto& band : bands)
        if (band.macro >= 0)
            filters.emplace_back().set (band.shape, sampleRate, band.hz, band.q, static_cast<double> (band.db), 0);
    if (const float cut = Tone::cutHz (now); cut > 0.0f)
        filters.emplace_back().set (Shape::highPass, sampleRate, static_cast<double> (cut), 0.7, 0.0, 0);
    const auto at = [&] (double hz) {
        double db = 0.0;
        for (const auto& filter : filters)
            db += filter.responseDb (juce::jmin (hz, sampleRate * 0.49), sampleRate);
        return static_cast<float> (db);
    };
    for (size_t i = 0; i < tone.size(); ++i)
        tone[i] = at (hzOf (static_cast<double> (i) / (toneSteps - 1)));

    for (size_t n = 0; n < nodes.size(); ++n)
    {
        auto& [macro, node] = nodes[n];
        node->setVisible (false);
        for (const auto& band : bands)
            if (band.macro == macro)
            {
                places[n] = { atHz (band.hz), atDb (now.bypass ? 0.0f : at (band.hz)) };
                node->setVisible (true);
                node->setCentrePosition (places[n].roundToInt());
                node->setAlpha (now.bypass ? 0.3f : 1.0f);
            }
    }
    repaint();
}

void Graphs::update (float seconds)
{
    listen();
    advanceHit (seconds);
    updateSpectrum (seconds);
    updateTone();
}

void Graphs::paint (juce::Graphics& g)
{
    g.setGradientFill (juce::ColourGradient (juce::Colour (0x0014110f), 0, 0, juce::Colour (0x5914110f), 0, 12, false));
    g.fillRect (getLocalBounds());
    g.setColour (colour::rule);
    g.fillRect (24.0f, 0.0f, 912.0f, 1.0f);

    const auto grid = colour::rule.withAlpha (0.19f);
    const auto label = [&] (const juce::String& text, float x, float baseline, juce::Colour colour,
                            juce::Justification place = juce::Justification::centred) {
        drawText (g, text, x, baseline + 0.5f, 13.0f, colour, place);
    };

    if (g.clipRegionIntersects (juce::Rectangle<int> (0, 0, juce::roundToInt (hitX + hitWidth) + 10, getHeight())))
    {
        label ("Input", hitX, 25.0f, colour::dim, juce::Justification::centredLeft);
        label ("Output", hitX + 48.0f, 25.0f, colour::gold, juce::Justification::centredLeft);
        g.setColour (grid);
        g.fillRect (hitX, middle, hitWidth, 1.0f);
        for (int t = 0; t <= 250; t += 50)
        {
            g.setColour (grid);
            g.fillRect (atMs (t), top, 1.0f, bottom - top);
            label (t == 0 ? "0 ms" : juce::String (t), atMs (t) + (t == 0 ? 9.0f : 0.0f), 182.0f, colour::dim);
        }

        // участок удара, на который влияет ручка под указателем
        for (const auto& shift : Dynamics::shifts (settings))
            if (hot >= 0 && shift.macro == hot)
            {
                g.setColour (colour::gold.withAlpha (0.12f));
                g.fillRect (juce::Rectangle<float>::leftTopRightBottom (atMs (shift.fromMs), top, atMs (juce::jmin (260.0, shift.toMs)), bottom));
            }
        if (settings.mode == Mode::toms && hot == 3) // Tight: после 180 мс
        {
            g.setColour (colour::gold.withAlpha (0.12f));
            g.fillRect (juce::Rectangle<float>::leftTopRightBottom (atMs (180.0), top, atMs (260.0), bottom));
        }

        if (hasHit)
        {
            constexpr float width = hitWidth / columns, soft = 24.0f; // переход от прошлого удара к новому, столбцов
            // у каждого удара свой масштаб, общий для входа и выхода: разница до и после видна как есть
            const auto edge = [&] (auto side, auto end, size_t c) {
                const float fromPast = (past.*side)[c].*end * 58.0f / juce::jmax (past.peak, 1.0e-4f);
                if (c >= captured)
                    return middle - fromPast;
                const float part = drawn >= static_cast<float> (columns) ? 1.0f : juce::jlimit (0.0f, 1.0f, (drawn - static_cast<float> (c)) / soft);
                const float now = (fresh.*side)[c].*end * 58.0f / juce::jmax (shownPeak, 1.0e-4f);
                return middle - (fromPast + (now - fromPast) * part);
            };
            const auto placeOf = [&] (size_t c) { return hitX + (static_cast<float> (c) + 0.5f) * width; };
            // впереди линии прошлый удар приглушён
            const float ahead = 1.0f - 0.72f * juce::jmin (1.0f, sinceStart / 0.07f);
            const auto fill = [&] (juce::Colour colour, float alpha) {
                const float front = drawn / static_cast<float> (columns);
                if (front >= 1.0f)
                {
                    g.setColour (colour.withAlpha (alpha));
                    return;
                }
                juce::ColourGradient gradient (colour.withAlpha (alpha), hitX, 0.0f, colour.withAlpha (alpha * ahead), hitX + hitWidth, 0.0f, false);
                gradient.addColour (static_cast<double> (juce::jmax (0.0f, front - soft / static_cast<float> (columns))), colour.withAlpha (alpha));
                gradient.addColour (static_cast<double> (front), colour.withAlpha (alpha * ahead));
                g.setGradientFill (gradient);
            };

            juce::Path dry;
            dry.startNewSubPath (hitX, middle);
            for (size_t c = 0; c < columns; ++c)
                dry.lineTo (placeOf (c), juce::jmin (middle, edge (&Hit::before, &Span::high, c)));
            dry.lineTo (hitX + hitWidth, middle);
            for (size_t c = columns; c-- > 0;)
                dry.lineTo (placeOf (c), juce::jmax (middle, edge (&Hit::before, &Span::low, c)));
            dry.closeSubPath();
            fill (colour::dim, 0.32f);
            g.fillPath (dry);

            if (! settings.bypass)
            {
                // верхний и нижний края волны наклонными отрезками: без ступенек на крутых участках
                juce::Path wet;
                wet.startNewSubPath (placeOf (0), edge (&Hit::after, &Span::high, 0));
                for (size_t c = 1; c < columns; ++c)
                    wet.lineTo (placeOf (c), edge (&Hit::after, &Span::high, c));
                for (size_t c = columns; c-- > 0;)
                    wet.lineTo (placeOf (c), edge (&Hit::after, &Span::low, c));
                wet.closeSubPath();
                fill (colour::glow, 0.19f);
                g.strokePath (wet, juce::PathStrokeType (4.5f, juce::PathStrokeType::curved));
                fill (colour::gold, 1.0f);
                g.fillPath (wet);
                g.strokePath (wet, juce::PathStrokeType (1.35f, juce::PathStrokeType::curved));
            }
        }
    }

    if (! g.clipRegionIntersects (juce::Rectangle<int> (490, 0, getWidth() - 490, getHeight())))
        return;

    label ("Tone, dB", toneX, 25.0f, colour::dim, juce::Justification::centredLeft);
    for (const int hz : { 50, 100, 200, 500, 1000, 2000, 5000, 10000 })
    {
        g.setColour (grid);
        g.fillRect (atHz (hz), top, 1.0f, bottom - top);
        if (hz != 100 && hz != 500 && hz != 2000)
            label (hz < 1000 ? juce::String (hz) : juce::String (hz / 1000) + "k", atHz (hz), 182.0f, colour::dim);
    }
    for (const int db : { -12, 0, 12 })
    {
        g.setColour (grid);
        g.fillRect (toneX, atDb (static_cast<float> (db)), toneWidth, 1.0f);
        label (withMinus ((db > 0 ? "+" : "") + juce::String (db)), toneX - 8.0f, atDb (static_cast<float> (db)) + 4.5f, colour::dim,
               juce::Justification::centredRight);
    }

    juce::Path sound;
    sound.startNewSubPath (toneX, bottom);
    for (size_t i = 0; i < points; ++i)
        sound.lineTo (toneX + toneWidth * static_cast<float> (i) / (points - 1), bottom - levels[i]);
    sound.lineTo (toneX + toneWidth, bottom);
    sound.closeSubPath();
    g.setColour (colour::dim.withAlpha (0.18f));
    g.fillPath (sound);

    if (! settings.bypass)
    {
        juce::Path curve;
        curve.startNewSubPath (toneX, atDb (tone[0]));
        for (size_t i = 1; i < tone.size(); ++i)
            curve.lineTo (toneX + toneWidth * static_cast<float> (i) / (toneSteps - 1), atDb (tone[i]));
        g.setColour (colour::glow.withAlpha (0.19f));
        g.strokePath (curve, juce::PathStrokeType (5.0f, juce::PathStrokeType::curved));
        g.setColour (colour::gold);
        g.strokePath (curve, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved));
    }

    for (size_t n = 0; n < nodes.size(); ++n)
    {
        if (! nodes[n].second->isVisible())
            continue;
        const auto at = places[n];
        const bool edge = at.x > 880.0f;
        label (nodes[n].second->getTitle(), edge ? at.x + 8.0f : at.x, at.y - 13.0f < top + 6.0f ? at.y + 24.0f : at.y - 13.0f,
               nodes[n].first == hot ? colour::gold : colour::ink,
               edge ? juce::Justification::centredRight : juce::Justification::centred);
    }
}

} // namespace drumit::ui
