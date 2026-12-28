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

    heard = false;
    processor.monitor.read ([&] (float in, float out) {
        input[static_cast<size_t> (written) & mask] = in;
        output[static_cast<size_t> (written) & mask] = out;
        const bool hit = onsets.process (&in, 1);
        if (hit && hitAt < 0)
            hitAt = written;
        ++written;
        heard = true;

        const auto end = hitAt + static_cast<juce::int64> (rate * shownMs / 1000.0) + latency;
        if (hitAt >= 0 && written > end)
        {
            capture();
            hitAt = -1;
        }
    });
}

void Graphs::capture()
{
    const double step = rate * shownMs / 1000.0 / columns;
    const auto start = hitAt - static_cast<juce::int64> (rate * static_cast<double> (beforeHitMs) / 1000.0);
    float peak = 1.0e-4f;

    const auto fill = [&] (const std::vector<float>& from, std::array<Span, columns>& to, int shift) {
        for (size_t c = 0; c < columns; ++c)
        {
            const auto a = start + shift + static_cast<juce::int64> (static_cast<double> (c) * step),
                       b = juce::jmax (a + 1, start + shift + static_cast<juce::int64> (static_cast<double> (c + 1) * step));
            Span span { 1.0e9f, -1.0e9f };
            for (auto i = a; i < b; ++i)
            {
                const float x = i < 0 ? 0.0f : from[static_cast<size_t> (i) & mask];
                span.low = juce::jmin (span.low, x);
                span.high = juce::jmax (span.high, x);
            }
            peak = juce::jmax (peak, span.high, -span.low);
            to[c] = span;
        }
    };
    fill (input, before, 0);
    fill (output, after, latency);

    // общий масштаб: разница до и после видна как есть
    for (auto* side : { &before, &after })
        for (auto& span : *side)
        {
            span.low *= 58.0f / peak;
            span.high *= 58.0f / peak;
        }
    hasHit = true;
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
    const auto shape = [&] (auto&& at, int count, bool band) {
        // полоса между краями или линия от точки к точке
        juce::Path path;
        float last = 0.0f;
        for (int i = 0; i < count; ++i)
        {
            auto [x, first, second] = at (i);
            // сначала ближний край: на подъёме и спаде волны линия идёт без ступенек
            if (std::abs (second - last) < std::abs (first - last))
                std::swap (first, second);
            if (i == 0)
                path.startNewSubPath (x, first);
            else
                path.lineTo (x, first);
            if (band)
                path.lineTo (x, second);
            last = band ? second : first;
        }
        return path;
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
            juce::Path dry;
            dry.startNewSubPath (hitX, middle);
            for (size_t c = 0; c < columns; ++c)
                dry.lineTo (hitX + static_cast<float> (c) * 0.5f, middle - juce::jmax (0.0f, before[c].high));
            dry.lineTo (hitX + hitWidth, middle);
            for (size_t c = columns; c-- > 0;)
                dry.lineTo (hitX + static_cast<float> (c) * 0.5f, middle - juce::jmin (0.0f, before[c].low));
            dry.closeSubPath();
            g.setColour (colour::dim.withAlpha (0.32f));
            g.fillPath (dry);

            if (! settings.bypass)
            {
                const auto wet = shape ([&] (int i) {
                    const auto& span = after[static_cast<size_t> (i)];
                    return std::tuple { hitX + static_cast<float> (i) * 0.5f, middle - span.high, middle - span.low };
                }, columns, true);
                g.setColour (colour::glow.withAlpha (0.19f));
                g.strokePath (wet, juce::PathStrokeType (4.5f));
                g.setColour (colour::gold);
                g.strokePath (wet, juce::PathStrokeType (1.35f));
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
        const auto curve = shape ([&] (int i) {
            const float y = atDb (tone[static_cast<size_t> (i)]);
            return std::tuple { toneX + toneWidth * static_cast<float> (i) / (toneSteps - 1), y, y };
        }, toneSteps, false);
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
