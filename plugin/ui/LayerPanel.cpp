#include "LayerPanel.h"

namespace drumit::ui
{

namespace
{
constexpr int firstRow = 129, rowHeight = 46;
const juce::Rectangle<int> hitArea { 66, 12, 660, 92 };
constexpr float quietestDb = -50.0f, loudestDb = 6.0f; // шкала ударов
constexpr int valueX = 884;
constexpr float waveLeft = 8.0f, waveWidth = 230.0f;
} // namespace

WaveView::WaveView (Samples& s, int m, int i) : samples (s), mode (m), slot (i), file (s.slot (m, i).file)
{
    setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
    const auto& sound = file->sound;
    // видно начало удара и часть хвоста, а не весь файл: иначе маркер не поставить точно
    shownMs = juce::jmin (file->toMs (sound.length()), juce::jmax (120.0, file->toMs (file->marker) + 250.0));
    const int shown = juce::jlimit (1, sound.length(), juce::roundToInt (shownMs * sound.rate / 1000.0));

    constexpr int columns = 230;
    std::array<float, columns> peaks {};
    float loudest = 1.0e-6f;
    for (size_t x = 0; x < peaks.size(); ++x)
    {
        const auto from = static_cast<int> (static_cast<juce::int64> (x) * shown / columns);
        const auto to = juce::jmax (from + 1, static_cast<int> (static_cast<juce::int64> (x + 1) * shown / columns));
        for (int k = from; k < juce::jmin (to, sound.length()); ++k)
            for (int c = 0; c < sound.channels; ++c)
                peaks[x] = juce::jmax (peaks[x], std::abs (sound.audio[static_cast<size_t> (c)][static_cast<size_t> (k)]));
        loudest = juce::jmax (loudest, peaks[x]);
    }
    const auto half = [&] (size_t x) { return 0.35f + 12.0f * peaks[x] / loudest; };
    wave.startNewSubPath (waveLeft, 13.0f);
    for (size_t x = 0; x < peaks.size(); ++x)
        wave.lineTo (waveLeft + static_cast<float> (x), 13.0f - half (x));
    for (size_t x = peaks.size(); x-- > 0;)
        wave.lineTo (waveLeft + static_cast<float> (x), 13.0f + half (x));
    wave.closeSubPath();
}

void WaveView::paint (juce::Graphics& g)
{
    g.setColour (juce::Colour (muted ? 0xff6d645c : 0xffcdb89c));
    g.fillPath (wave);
    const float x = waveLeft + waveWidth * static_cast<float> (samples.slot (mode, slot).markerMs / shownMs);
    g.setColour (colour::gold);
    g.fillRect (x - 0.8f, 0.0f, 1.6f, 26.0f);
}

void WaveView::moveTo (double ms)
{
    samples.setMarker (mode, slot, juce::jlimit (0.0, shownMs, ms));
    repaint();
}

void WaveView::mouseDown (const juce::MouseEvent&) { dragFrom = samples.slot (mode, slot).markerMs; }

void WaveView::mouseDrag (const juce::MouseEvent& e)
{
    // Shift - в 8 раз точнее
    const double speed = shownMs / static_cast<double> (waveWidth) * (e.mods.isShiftDown() ? 0.125 : 1.0);
    moveTo (dragFrom + e.getDistanceFromDragStartX() * speed);
}

void WaveView::mouseDoubleClick (const juce::MouseEvent&) { findAttack(); }

void WaveView::findAttack() { moveTo (file->toMs (file->marker)); }

juce::String WaveView::getTooltip()
{
    return "Attack: " + juce::String (samples.slot (mode, slot).markerMs, 1) + " ms\n"
           + ru ("Эта точка сэмпла совпадёт с ударом. Тяните, двойной щелчок найдёт её заново.");
}

// ---------------------------------------------------------------------------------------------

HitView::HitView (juce::RangedAudioParameter& p, juce::String title, juce::String hint, HitTrace& t)
    : Control (p, std::move (title), std::move (hint)), trace (t)
{
    setSliderStyle (juce::Slider::LinearBarVertical);
    setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
    setSliderSnapsToMousePosition (true);
    setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
    trace.read ([] (const HitTrace::Moment&) {}); // пока панель была закрыта, скопилось старое
}

// линия стоит на той же шкале, что и удары, а не растянута на весь ход параметра
double HitView::valueToProportionOfLength (double db)
{
    return (db - static_cast<double> (quietestDb)) / static_cast<double> (loudestDb - quietestDb);
}

double HitView::proportionOfLengthToValue (double part)
{
    return juce::jlimit (getMinimum(), getMaximum(), static_cast<double> (quietestDb) + part * static_cast<double> (loudestDb - quietestDb));
}

float HitView::heightOf (float db) const
{
    return static_cast<float> (getHeight()) * juce::jlimit (0.0f, 1.0f, (loudestDb - db) / (loudestDb - quietestDb));
}

void HitView::update()
{
    bool moved = false;
    trace.read ([&] (const HitTrace::Moment& moment) {
        // через секунду тишины картина останавливается: порог удобно ставить и после остановки воспроизведения
        quiet = moment.level > quietestDb ? 0 : quiet + 1;
        if (quiet > juce::roundToInt (1000.0 / HitTrace::momentMs))
            return;
        moments[next] = moment;
        next = (next + 1) % moments.size();
        heard |= quiet == 0;
        moved = true;
    });
    if (moved && heard)
        repaint();
}

void HitView::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    g.setColour (juce::Colour (0x66110e0c));
    g.fillRoundedRectangle (area, 3.0f);
    g.setColour (colour::rule.withAlpha (0.19f));
    for (const float db : { 0.0f, -20.0f, -40.0f })
        g.fillRect (0.0f, heightOf (db), area.getWidth(), 1.0f);

    const auto threshold = static_cast<float> (getValue());
    if (! heard)
        drawText (g, "Play the track to see its hits", area.getCentreX(), area.getCentreY() + 5.0f, 13.5f, colour::dim);
    else
    {
        const float width = area.getWidth() / static_cast<float> (shown);
        const auto at = [this] (size_t i) -> const HitTrace::Moment& { return moments[(next + i) % shown]; };
        juce::Path level;
        level.startNewSubPath (0.0f, area.getBottom());
        for (size_t i = 0; i < shown; ++i)
            level.lineTo ((static_cast<float> (i) + 0.5f) * width, heightOf (at (i).level));
        level.lineTo (area.getRight(), area.getBottom());
        level.closeSubPath();
        g.setColour (colour::dim.withAlpha (0.25f));
        g.fillPath (level);

        for (size_t i = 0; i < shown; ++i)
        {
            const auto& moment = at (i);
            if (moment.hit <= quietestDb)
                continue;
            const float x = (static_cast<float> (i) + 0.5f) * width, y = heightOf (moment.hit);
            const bool fires = moment.hit >= threshold && ! moment.tooSoon;
            if (fires)
            {
                g.setColour (colour::glow.withAlpha (0.2f));
                g.fillEllipse (juce::Rectangle<float> (13.0f, 13.0f).withCentre ({ x, y }));
            }
            g.setColour (fires ? colour::gold : juce::Colour (0xff857a70));
            g.fillRect (x - 0.75f, y, 1.5f, area.getBottom() - y);
            g.fillEllipse (juce::Rectangle<float> (6.0f, 6.0f).withCentre ({ x, y }));
        }
    }

    const float y = heightOf (threshold);
    g.setColour (colour::glow.withAlpha (over ? 0.3f : 0.15f));
    g.fillRect (0.0f, y - 2.5f, area.getWidth(), 5.0f);
    g.setColour (over ? juce::Colours::white : colour::gold);
    g.fillRect (0.0f, y - 0.75f, area.getWidth(), 1.5f);
    g.fillRoundedRectangle (juce::Rectangle<float> (18.0f, 7.0f).withCentre ({ area.getRight() - 14.0f, y }), 2.0f);
}

// ---------------------------------------------------------------------------------------------

LayerPanel::LayerPanel (Processor& p, int m, std::function<void (int)> c)
    : processor (p), mode (m),
      hits (parameter (modeId (m, "Layer Threshold")), "Threshold",
            ru ("Тяните линию: удары выше неё, золотые, запускают сэмплы, серые - нет. 0 dB - обычный удар этой дорожки."), p.hits()),
      choose (std::move (c))
{
    setSize (Artwork::width, height);
    hits.setBounds (hitArea);
    addAndMakeVisible (hits);
    update();
}

int LayerPanel::rowAt (juce::Point<int> at)
{
    const int row = (at.y - firstRow) / rowHeight;
    return at.y < firstRow || row >= LayerSettings::slots ? -1 : row;
}

void LayerPanel::setTarget (int slot)
{
    if (std::exchange (target, slot) != slot)
        repaint();
}

juce::RangedAudioParameter& LayerPanel::parameter (const juce::String& name) const
{
    auto* found = processor.parameters().getParameter (name);
    jassert (found != nullptr);
    return *found;
}

Button& LayerPanel::button (juce::Rectangle<int> bounds, const char* name, Button::Paint paint, const char* hint)
{
    auto made = std::make_unique<Button> (name, std::move (paint));
    made->setBounds (bounds);
    made->setTooltip (juce::String (name) + "\n" + ru (hint));
    addAndMakeVisible (*made);
    auto& result = *made;
    widgets.push_back (std::move (made));
    return result;
}

void LayerPanel::build()
{
    toggles.clear();
    widgets.clear();
    waves = {};
    solos = {};
    polarities = {};

    const auto number = [this] (const juce::String& id, const char* title, const char* hint, int x, int y, float size, int width, juce::Colour tint) {
        auto made = std::make_unique<Number> (parameter (id), title, ru (hint), size, tint);
        made->setBounds (x - width / 2, y - 20, width, 30);
        addAndMakeVisible (*made);
        widgets.push_back (std::move (made));
    };
    number (modeId (mode, "Layer Threshold"), "Threshold", "Удары, которые тише обычного больше чем на столько, сэмплы не запускают.", valueX, 36, 15, 84, colour::gold);
    number (modeId (mode, "Layer Dynamics"), "Dynamics", "Насколько громкость сэмпла повторяет силу удара. 0 - все удары одинаковые.", valueX, 66, 15, 84, colour::gold);
    number (modeId (mode, "Layer Retrigger"), "Retrigger", "Наименьшее время между двумя запусками. Больше - меньше двойных срабатываний.", valueX, 96, 15, 84, colour::gold);

    auto& samples = processor.samples;
    for (int i = 0; i < LayerSettings::slots; ++i)
    {
        const int y = firstRow + rowHeight * i;
        const auto icon = [&] (int x, Icon which, const char* name, const char* hint) -> Button& {
            return button ({ x, y + 5, 36, 36 }, name, Button::icon (which, 20), hint);
        };
        if (samples.canUndo (mode, i))
            icon (849, Icon::undo, "Undo", "Вернуть сэмпл, который был до последней замены или удаления.").onClick = [this, i] { processor.samples.undo (mode, i); };

        if (samples.slot (mode, i).file == nullptr)
        {
            button ({ 80, y + 2, 420, 42 }, "Add sample",
                    [] (juce::Graphics& g, juce::Rectangle<float>, bool, bool over) {
                        const auto tint = over ? colour::gold : colour::ink;
                        drawIcon (g, Icon::plus, { 10, 12, 18, 18 }, tint);
                        drawText (g, "Drop WAV or choose file", 46, 26, 15, tint, juce::Justification::centredLeft);
                    },
                    "WAV, моно или стерео, 44,1-96 кГц, до 10 секунд.")
                .onClick = [this, i] { choose (i); };
            continue;
        }

        icon (76, Icon::play, "Play", "Прослушать сэмпл с громкостью обычного удара. В DAW звук должен быть включён.").onClick = [this, i] { processor.samples.audition (mode, i); };

        auto wave = std::make_unique<WaveView> (samples, mode, i);
        wave->setBounds (118, y + 19, 246, 26);
        addAndMakeVisible (*wave);
        waves[static_cast<size_t> (i)] = wave.get();
        widgets.push_back (std::move (wave));

        icon (382, Icon::align, "Find attack", "Поставить маркер на начало удара автоматически.").onClick = [this, i] { waves[static_cast<size_t> (i)]->findAttack(); };
        const auto toggle = [&] (int x, Icon which, const char* name, const char* id, const char* hint) {
            auto& made = icon (x, which, name, hint);
            made.setClickingTogglesState (true);
            toggles.push_back (std::make_unique<juce::ButtonParameterAttachment> (parameter (layerId (mode, i, id)), made));
        };
        toggle (424, Icon::polarity, "Polarity", "Invert", "");
        polarities[static_cast<size_t> (i)] = static_cast<Button*> (widgets.back().get());
        sides[static_cast<size_t> (i)] = 2;
        number (layerId (mode, i, "Level"), "Level", "Громкость этого слоя.", 514, y + 28, 14, 80, colour::ink);
        number (layerId (mode, i, "Pitch"), "Pitch", "Высота в полутонах, длина меняется вместе с ней.", 603, y + 28, 14, 70, colour::ink);
        number (layerId (mode, i, "Offset"), "Offset", "Сдвиг слоя относительно удара.", 696, y + 28, 14, 84, colour::ink);
        toggle (770, Icon::mute, "Mute", "Mute", "Выключить слой. Важнее, чем Solo.");
        auto& solo = icon (814, Icon::solo, "Solo", "Слышать только этот слой и живой барабан. Сбрасывается при открытии проекта.");
        solo.onClick = [this, i] {
            auto& flag = processor.solo (mode, i);
            flag.store (! flag.load());
        };
        solos[static_cast<size_t> (i)] = &solo;
        icon (884, Icon::remove, "Remove", "Убрать сэмпл из слота.").onClick = [this, i] { processor.samples.set (mode, i, nullptr); };
    }
    repaint();
}

void LayerPanel::update()
{
    hits.update();
    if (std::exchange (version, processor.samples.version()) != processor.samples.version())
        build();

    const auto now = processor.settings();
    for (size_t i = 0; i < waves.size(); ++i)
    {
        if (waves[i] == nullptr)
            continue;
        const auto& slot = now.layers.slot[i];
        solos[i]->setToggleState (slot.solo, juce::dontSendNotification);
        if (const int side = processor.samples.polarity (mode, static_cast<int> (i)); std::exchange (sides[i], side) != side)
            polarities[i]->setTooltip (ru (side == 0 ? "Polarity\nСторона волны подберётся сама после первого удара, чтобы сэмпл не съедал низ. Кнопка переворачивает выбор."
                                           : side > 0 ? "Polarity\nПодобрано: волна как в файле. Кнопка переворачивает выбор."
                                                      : "Polarity\nПодобрано: волна перевёрнута, так сэмпл не съедает низ. Кнопка переворачивает выбор."));
        if (std::exchange (waves[i]->muted, slot.mute) != slot.mute)
            waves[i]->repaint();
    }
}

void LayerPanel::paint (juce::Graphics& g)
{
    const auto left = juce::Justification::centredLeft;
    g.setGradientFill (juce::ColourGradient (juce::Colour (0x0014110f), 0, 0, juce::Colour (0x5914110f), 0, 12, false));
    g.fillAll();
    if (target >= 0)
    {
        g.setColour (juce::Colour (0x334a3824));
        g.fillRect (24, firstRow + rowHeight * target, 912, rowHeight);
    }
    g.setColour (colour::rule);
    g.fillRect (24.0f, 0.0f, 912.0f, 1.0f);
    for (int i = 0; i < LayerSettings::slots; ++i)
        g.fillRect (24.0f, static_cast<float> (firstRow + rowHeight * i), 912.0f, 1.0f);

    for (const int db : { 0, -20, -40 })
    {
        const float part = (loudestDb - static_cast<float> (db)) / (loudestDb - quietestDb);
        drawText (g, db == 0 ? "0 dB" : withMinus (juce::String (db)), 58, hitArea.toFloat().getY() + hitArea.toFloat().getHeight() * part + 5.0f,
                  13, colour::dim, juce::Justification::centredRight);
    }
    drawText (g, "Threshold", 752, 36, 15, colour::dim, left);
    drawText (g, "Dynamics", 752, 66, 15, colour::dim, left);
    drawText (g, "Retrigger", 752, 96, 15, colour::dim, left);
    drawText (g, "File and attack marker", 126, 123, 13.5f, colour::dim, left);
    drawText (g, "Level", 514, 123, 13.5f, colour::dim);
    drawText (g, "Pitch", 603, 123, 13.5f, colour::dim);
    drawText (g, "Offset", 696, 123, 13.5f, colour::dim);

    for (int i = 0; i < LayerSettings::slots; ++i)
    {
        const auto file = processor.samples.slot (mode, i).file;
        const auto y = static_cast<float> (firstRow + rowHeight * i);
        drawText (g, juce::String (i + 1), 48, y + 28.0f, 16, file == nullptr ? colour::dim : colour::gold);
        if (file == nullptr)
            continue;
        g.setColour (colour::ink);
        g.setFont (font (14, Weight::regular));
        g.drawText (file->name, juce::Rectangle<float> (126.0f, y + 1.0f, 246.0f, 20.0f), left, true);
    }
}

} // namespace drumit::ui
