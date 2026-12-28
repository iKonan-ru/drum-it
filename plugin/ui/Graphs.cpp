#include "Graphs.h"

namespace drumit::ui
{

namespace
{
constexpr float toneX = 62.0f, toneWidth = 862.0f;
constexpr float top = 40.0f, bottom = 162.0f, middle = 101.0f;

float atHz (double hz) { return toneX + toneWidth * static_cast<float> (std::log (hz / 20.0) / std::log (1000.0)); }
float atDb (float db) { return middle - juce::jlimit (-17.0f, 17.0f, db) * 3.5f; }
double hzOf (double part) { return 20.0 * std::pow (1000.0, part); }
} // namespace

Graphs::Graphs (Processor& p) : processor (p)
{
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
        const auto length = static_cast<size_t> (juce::nextPowerOfTwo (static_cast<int> (rate * 0.4)));
        input.assign (length, 0.0f);
        output.assign (length, 0.0f);
        mask = length - 1;
        written = 0;

        const int order = rate < 60000.0 ? 12 : rate < 120000.0 ? 13 : 14;
        transform = std::make_unique<juce::dsp::FFT> (order);
        window.resize (static_cast<size_t> (transform->getSize()));
        juce::dsp::WindowingFunction<float>::fillWindowingTables (window.data(), window.size(),
                                                                  juce::dsp::WindowingFunction<float>::hann, false);
        spectrum.resize (window.size() * 2);
    }
    latency = processor.getLatencySamples();

    heard = false;
    processor.monitor.read ([&] (float in, float out) {
        input[static_cast<size_t> (written) & mask] = in;
        output[static_cast<size_t> (written) & mask] = out;
        ++written;
        heard = true;
    });
}

void Graphs::updateSpectrum (float seconds)
{
    if (transform == nullptr)
        return;

    bool moved = false;
    // вход отстаёт на задержку плагина: оба спектра - одного и того же мгновения
    const auto follow = [&] (const std::vector<float>& from, int late, Curve& curve) {
        std::array<float, points> raw {}, wanted {};
        wanted.fill (-120.0f);
        if (heard)
        {
            const auto size = window.size();
            for (size_t i = 0; i < size; ++i)
                spectrum[i] = window[i] * from[(static_cast<size_t> (written - late) - size + i) & mask];
            std::fill (spectrum.begin() + static_cast<std::ptrdiff_t> (size), spectrum.end(), 0.0f);
            transform->performFrequencyOnlyForwardTransform (spectrum.data(), true);

            const double binHz = rate / static_cast<double> (size);
            const double half = std::pow (1000.0, 0.5 / (points - 1));
            for (size_t i = 0; i < points; ++i)
            {
                const double hz = hzOf (static_cast<double> (i) / (points - 1));
                const double low = hz / half / binHz, high = juce::jmin (hz * half / binHz, static_cast<double> (size / 2 - 1));
                const auto first = static_cast<size_t> (low);
                const float part = static_cast<float> (low - static_cast<double> (first));
                float level = spectrum[first] + (spectrum[first + 1] - spectrum[first]) * part;
                for (auto k = first + 1; static_cast<double> (k) <= high; ++k)
                    level = juce::jmax (level, spectrum[k]);
                // наклон 3 дБ на октаву: верх барабанов не прячется у нижнего края
                raw[i] = juce::Decibels::gainToDecibels (level * 4.0f / static_cast<float> (size), -120.0f)
                         + 3.0f * static_cast<float> (std::log2 (hz / 1000.0));
            }
            // сглаживание около 1/6 октавы: форма видна, а частокол - нет
            for (int i = 0; i < points; ++i)
            {
                float sum = 0.0f, weight = 0.0f;
                for (int k = -5; k <= 5; ++k)
                {
                    const float w = std::exp (-0.5f * static_cast<float> (k * k) / 4.0f);
                    sum += w * raw[static_cast<size_t> (juce::jlimit (0, points - 1, i + k))];
                    weight += w;
                }
                wanted[static_cast<size_t> (i)] = juce::jmax (-120.0f, sum / weight);
            }
        }
        // спад начинается сразу во всей кривой, иначе она рвётся на ступеньки
        const auto highest = [] (const std::array<float, points>& of) { return *std::max_element (of.begin(), of.end()); };
        curve.hold = highest (wanted) >= highest (curve.db) ? 0.15f : curve.hold - seconds;
        for (size_t i = 0; i < points; ++i)
        {
            auto& level = curve.db[i];
            const float was = level;
            if (wanted[i] >= level)
                level += (wanted[i] - level) * (1.0f - std::exp (-seconds / 0.012f));
            else if (curve.hold < 0.0f) // форма удара держится, потом ровно опускается
                level = juce::jmax (wanted[i], level - 55.0f * seconds);
            moved |= std::abs (level - was) > 0.01f && level > loudest - 60.0f;
        }
    };
    follow (input, latency, before);
    follow (output, 0, after);

    // верх графика - по самому громкому месту: тихая дорожка видна так же хорошо, как громкая
    float peak = -70.0f;
    for (size_t i = 0; i < points; ++i)
        peak = juce::jmax (peak, before.db[i], after.db[i]);
    if (peak > loudest)
        loudest += (peak - loudest) * (1.0f - std::exp (-seconds / 0.05f));
    else if (heard)
        loudest = juce::jmax (peak, loudest - 1.5f * seconds);

    if (moved)
        repaint();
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

    label ("Input", toneX, 25.0f, colour::dim, juce::Justification::centredLeft);
    label ("Output", toneX + 48.0f, 25.0f, colour::glow, juce::Justification::centredLeft);
    label ("Tone, dB", toneX + toneWidth, 25.0f, colour::gold, juce::Justification::centredRight);
    for (const int hz : { 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000 })
    {
        g.setColour (grid);
        g.fillRect (atHz (hz), top, 1.0f, bottom - top);
        label (hz < 1000 ? juce::String (hz) : juce::String (hz / 1000) + "k", atHz (hz), 182.0f, colour::dim);
    }
    for (const int db : { -12, 0, 12 })
    {
        g.setColour (grid);
        g.fillRect (toneX, atDb (static_cast<float> (db)), toneWidth, 1.0f);
        label (withMinus ((db > 0 ? "+" : "") + juce::String (db)), toneX - 8.0f, atDb (static_cast<float> (db)) + 4.5f, colour::dim,
               juce::Justification::centredRight);
    }

    const auto line = [&] (const Curve& levels) {
        const auto at = [&] (size_t i) { return bottom - juce::jlimit (0.0f, bottom - top, (levels.db[i] - loudest + 45.0f) * 2.5f); };
        juce::Path path;
        path.startNewSubPath (toneX, at (0));
        for (size_t i = 1; i < points; ++i)
            path.lineTo (toneX + toneWidth * static_cast<float> (i) / (points - 1), at (i));
        return path;
    };
    const auto area = [&] (juce::Path path) {
        path.lineTo (toneX + toneWidth, bottom);
        path.lineTo (toneX, bottom);
        path.closeSubPath();
        return path;
    };
    const juce::PathStrokeType thinLine (1.0f, juce::PathStrokeType::curved);
    const auto dry = line (before);
    if (! settings.bypass)
    {
        const auto wet = line (after);
        g.setGradientFill (juce::ColourGradient (colour::glow.withAlpha (0.36f), 0, top, colour::glow.withAlpha (0.10f), 0, bottom, false));
        g.fillPath (area (wet));
        g.setColour (colour::glow.withAlpha (0.85f));
        g.strokePath (wet, thinLine);
    }
    g.setColour (colour::dim.withAlpha (0.20f));
    g.fillPath (area (dry));
    g.setColour (colour::dim.withAlpha (0.55f));
    g.strokePath (dry, thinLine);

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
        const bool edge = at.x > 890.0f;
        label (nodes[n].second->getTitle(), edge ? at.x + 8.0f : at.x, at.y - 13.0f < top + 6.0f ? at.y + 24.0f : at.y - 13.0f,
               nodes[n].first == hot ? colour::gold : colour::ink,
               edge ? juce::Justification::centredRight : juce::Justification::centred);
    }
}

} // namespace drumit::ui
