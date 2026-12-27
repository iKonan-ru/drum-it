#include "Editor.h"

namespace drumit::ui
{

namespace
{
constexpr std::array<float, 4> dialX { 138, 280, 680, 822 };
constexpr float dialY = 318.0f;

// подсказки ручек, порядок - как в Parameters.cpp
const char* hintOf (int mode, int macro)
{
    static const std::array<std::array<const char*, 5>, 8> list { {
        { "Глубина и вес низа. Длину удара не меняет.", "Сила первых 22 мс удара.", "Щелчок колотушки. Не зависит от Punch.",
          "Собранность: больше - короче хвост." },
        { "Плотность тела рабочего.", "Сила начала удара.", "Звонкость и читаемость.", "Короткая искусственная комната.",
          "Длина собственного хвоста барабана." },
        { "Плотность железа, нижняя середина.", "Смягчает удар палочки и резкие всплески верха.", "Шорох тарелок после удара.",
          "Воздух на самом верху." },
        { "Поддержка тела альтов и обертонов напольных.", "Палочка: первые 24 мс.", "Длина тела удара.",
          "Убирает поздний гул напольных." },
        { "Плотность тарелок.", "Сдерживает резкие крэши.", "Блеск на верхах.", "Ширина стерео, центр не меняется." },
        { "Подмес сильно сжатой комнаты.", "Слышимая длина комнаты.", "Темнее или ярче.", "Ширина комнаты." },
        { "Тело ручных барабанов.", "Насколько выделяется каждый удар.", "Яркость шейкера и бубна.", "Короткая комната." },
        { "Склейка: предел общей компрессии.", "Больше - удар дольше проходит до сжатия. Работает, когда Glue выше нуля.",
          "Подмес плотной параллельной ветви.", "Насыщение, тепло." },
    } };
    return list[static_cast<size_t> (mode - 1)][static_cast<size_t> (macro)];
}

// кнопка окна сообщений; главная - золотая
Button::Paint pill (const juce::String& text, bool primary = false)
{
    return [text, primary] (juce::Graphics& g, juce::Rectangle<float> area, bool chosen, bool over) {
        g.setColour (primary ? colour::gold.withMultipliedBrightness (over ? 1.0f : 0.94f) : juce::Colour (over ? 0xff4a3824 : 0xff39322e));
        g.fillRoundedRectangle (area, 5.0f);
        if (chosen)
        {
            g.setColour (colour::gold);
            g.drawRoundedRectangle (area.reduced (0.5f), 5.0f, 1.0f);
        }
        g.setColour (primary ? juce::Colour (0xff241b10) : chosen ? colour::gold : colour::ink);
        g.setFont (font (15, Weight::regular));
        g.drawText (text, area, juce::Justification::centred, false);
    };
}

juce::Rectangle<int> around (float x, float y, int width) { return { juce::roundToInt (x) - width / 2, juce::roundToInt (y) - 17, width, 24 }; }
} // namespace

// ---------------------------------------------------------------------------------------------

Overlay::Overlay (juce::Rectangle<int> p, std::function<void()> c) : panel (p), close (std::move (c)) {}

void Overlay::addItem (std::unique_ptr<juce::Component> item, juce::Rectangle<int> inPanel)
{
    addAndMakeVisible (*item);
    item->setBounds (inPanel + panel.getPosition());
    items.push_back (std::move (item));
}

void Overlay::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xb80f0d0c));
    const auto area = panel.toFloat();
    for (int i = 6; i > 0; --i) // мягкая тень
    {
        g.setColour (juce::Colours::black.withAlpha (0.07f));
        g.fillRoundedRectangle (area.translated (0.0f, 8.0f).expanded (static_cast<float> (i) * 3.0f), 9.0f + static_cast<float> (i) * 3.0f);
    }
    g.setColour (juce::Colour (0xf7211e1c));
    g.fillRoundedRectangle (area, 9.0f);
    g.setColour (juce::Colour (0xff95887b));
    g.drawRoundedRectangle (area.reduced (0.5f), 9.0f, 1.0f);
    if (onPaint)
    {
        g.setOrigin (panel.getPosition());
        onPaint (g);
    }
}

void Overlay::mouseDown (const juce::MouseEvent& e)
{
    if (! panel.contains (e.getPosition()))
        close();
}

// ---------------------------------------------------------------------------------------------

Content::Content (Processor& p, Panel start, std::function<void (Panel)> panelChanged, std::function<void (float)> scaleChanged,
                  std::function<float()> scale)
    : processor (p), state (p.parameters()), panel (start), onPanel (std::move (panelChanged)), onScale (std::move (scaleChanged)),
      currentScale (std::move (scale))
{
    modeWatch = std::make_unique<juce::ParameterAttachment> (parameter (id::mode), [this] (float) { triggerAsyncUpdate(); });
    handleAsyncUpdate();
}

Content::~Content() { cancelPendingUpdate(); }

juce::RangedAudioParameter& Content::parameter (const juce::String& name) const
{
    auto* found = state.getParameter (name);
    jassert (found != nullptr);
    return *found;
}

void Content::setChoice (const juce::String& name, int index)
{
    auto& target = parameter (name);
    target.beginChangeGesture();
    target.setValueNotifyingHost (target.convertTo0to1 (static_cast<float> (index)));
    target.endChangeGesture();
}

template <typename Type, typename... Arguments>
Type& Content::add (juce::Rectangle<int> bounds, Arguments&&... arguments)
{
    auto made = std::make_unique<Type> (std::forward<Arguments> (arguments)...);
    auto& result = *made;
    if (! bounds.isEmpty())
        result.setBounds (bounds);
    addAndMakeVisible (result);
    widgets.push_back (std::move (made));
    return result;
}

Number& Content::addNumber (const juce::String& name, const juce::String& title, const juce::String& text, float x, float y,
                            float size, int width)
{
    return add<Number> (around (x, y, width).expanded (0, 3), parameter (name), title, text, size);
}

Button& Content::addToggle (const juce::String& name, juce::Rectangle<int> bounds, Button::Paint paint, const juce::String& tooltip)
{
    auto& button = add<Button> (bounds, parameter (name).getName (64), std::move (paint));
    button.setClickingTogglesState (true);
    button.setTooltip (tooltip);
    toggles.push_back (std::make_unique<juce::ButtonParameterAttachment> (parameter (name), button));
    return button;
}

// ручка, число и точка одного параметра подсвечивают один участок графика
void Content::watch (Control& control, int macro)
{
    control.onHover = [this, macro] (bool over) {
        if (graphs != nullptr)
            graphs->setHot (over ? macro : -1);
    };
    control.effect = [this, macro] { return effect (macro); };
}

juce::String Content::effect (int macro) const
{
    const auto now = processor.settings();
    const auto text = [] (float db) {
        return ru (" Сейчас ") + withMinus ((db > 0.0f ? "+" : "") + juce::String (db, 1)) + " dB.";
    };
    for (const auto& band : Tone::points (now, 70.0))
        if (band.macro == macro)
            return text (band.db);
    for (const auto& shift : Dynamics::shifts (now))
        if (shift.macro == macro)
            return text (shift.db);
    return {};
}

// ---------------------------------------------------------------------------------------------

void Content::handleAsyncUpdate()
{
    overlay.reset();
    graphs.reset();
    layers.reset();
    layerButton = logo = presetName = nullptr;
    toggles.clear();
    main.clear();
    characters.clear();
    qualities.clear();
    labels.clear();
    busPunch = nullptr;
    reductionMeter = nullptr;
    widgets.clear();

    mode = juce::roundToInt (state.getRawParameterValue (id::mode)->load());
    addCommon();
    mode > 0 ? addMode() : addPicker();
    setSize (Artwork::width, wantedHeight());
    refresh();
    onPanel (panel);
    repaint();
}

void Content::addCommon()
{
    logo = &add<Button> ({ 38, 13, 176, 36 }, "Settings", [this] (juce::Graphics& g, juce::Rectangle<float>, bool, bool over) {
        g.setOpacity (over ? 1.0f : 0.92f);
        drawLogo (g, { 0.0f, 1.5f });
        if (! updateReady)
            return;
        const juce::Rectangle<float> lamp (160.0f, 13.5f, 9.0f, 9.0f);
        g.setColour (colour::glow.withAlpha (0.14f));
        for (const float spread : { 5.0f, 3.5f, 2.0f })
            g.fillEllipse (lamp.expanded (spread));
        g.setColour (colour::gold);
        g.fillEllipse (lamp);
    });
    logo->onClick = [this] { openMenu(); };
    updateChange = -1; // подсказка и огонёк - заново
    addPresets();

    addToggle (id::bypass, { 776, 10, 160, 42 },
               [] (juce::Graphics& g, juce::Rectangle<float>, bool on, bool over) {
                   drawText (g, "Bypass", 51, 27, 17, on ? colour::gold : over ? juce::Colours::white : colour::ink);
                   drawIcon (g, Icon::power, { 124, 9, 23, 23 }, on ? juce::Colour (0xff7d746c) : colour::gold);
               },
               ru ("Bypass\nИсходный звук без обработки, с той же задержкой."));

    inputMeter = &add<Meter> ({ 19, 174, 18, 294 }, Meter::Kind::level);
    outputMeter = &add<Meter> ({ 923, 174, 18, 294 }, Meter::Kind::level);
    outputMeter->setTooltip (ru ("Out\nПики на выходе. Красная лампа - выше 0 dBFS, щелчок её гасит."));
    labels.push_back ({ "Out", 934, 493, 12.5f });

    const auto inputHint = ru ("Раскачка: выше - сильнее работают компрессор и насыщение. Громкость самой дорожки плагин учитывает сам."),
               outputHint = ru ("Итоговая громкость, всегда последняя в цепочке.");
    auto& input = add<Dial> ({}, parameter (id::input), "Input", inputHint, Dial::trim (false), juce::Point<float> (63, 565), artwork);
    auto& output = add<Dial> ({}, parameter (id::output), "Output", outputHint, Dial::trim (true), juce::Point<float> (897, 565), artwork);
    auto& inputNumber = addNumber (id::input, "Input", inputHint, 144, 590, 17, 90);
    auto& outputNumber = addNumber (id::output, "Output", outputHint, 816, 590, 17, 90);
    labels.push_back ({ "Input", 144, 557, 16 });
    labels.push_back ({ "Output", 816, 557, 16 });

    // Link: одна ручка вверх, другая на столько же вниз
    const auto link = [this] (Control& control, const char* other) {
        control.onUserChange = [this, other] (double before, double after) {
            if (state.getRawParameterValue (id::link)->load() < 0.5f)
                return;
            auto& target = parameter (other);
            const float now = target.convertFrom0to1 (target.getValue());
            target.setValueNotifyingHost (target.convertTo0to1 (now - static_cast<float> (after - before)));
        };
    };
    link (input, id::output);
    link (inputNumber, id::output);
    link (output, id::input);
    link (outputNumber, id::input);

    addToggle (id::link, { 208, 545, 42, 42 }, Button::icon (Icon::link, 26), ru ("Link\nInput вверх - Output на столько же вниз."));
    addToggle (id::autoGain, { 655, 566, 51, 33 }, Button::toggle(),
               ru ("Auto Gain\nДержит громкость до и после близкой, чтобы сравнивать честно. Число - текущая поправка."));
    labels.push_back ({ "Auto Gain", 702, 557, 16 });
}

void Content::addMode()
{
    const auto names = macroNames (mode);
    const auto title = modeNames()[mode - 1];

    auto& graphButton = add<Button> ({ 690, 12, 38, 38 }, "Graphs", Button::icon (Icon::graph, 22));
    graphButton.setToggleState (shownPanel() == Panel::graphs, juce::dontSendNotification);
    graphButton.setTooltip (ru ("Graphs\nПоследний удар до и после, спектр и кривая тона."));
    graphButton.onClick = [this] { toggle (Panel::graphs); };

    const auto icon = static_cast<Icon> (mode - 1);
    add<Button> ({ 30, 74, 252, 56 }, "Mode",
                 [icon, title] (juce::Graphics& g, juce::Rectangle<float>, bool, bool over) {
                     const auto tint = over ? juce::Colours::white : colour::ink;
                     drawIcon (g, icon, { 7, 8, 40, 40 }, tint);
                     g.setColour (colour::rule);
                     g.fillRect (67.0f, 11.0f, 1.0f, 34.0f);
                     drawText (g, title, 92, 33, 22, tint, juce::Justification::centredLeft);
                     const float end = 92.0f + juce::GlyphArrangement::getStringWidth (font (22, thin (g)), title);
                     drawIcon (g, Icon::down, { end + 14.0f, 22, 14, 14 }, tint);
                 })
        .onClick = [this] { openModes(); };

    // характер
    if (auto* character = dynamic_cast<juce::AudioParameterChoice*> (state.getParameter (modeId (mode, "Character"))))
        for (int i = 0; i < character->choices.size(); ++i)
        {
            auto& button = add<Button> ({ 294 + 126 * i, 78, 120, 46 }, character->choices[i], Button::word (character->choices[i], 19));
            button.onClick = [this, i] { setChoice (modeId (mode, "Character"), i); };
            characters.emplace_back (&button, i);
        }

    const auto switchAt = [&] (const char* name, const char* text) {
        addToggle (modeId (mode, name), { 866, 85, 51, 33 }, Button::toggle(), juce::String (name) + "\n" + ru (text));
        labels.push_back ({ name, 788, 108, 18 });
    };
    const auto kind = static_cast<Mode> (mode);
    if (kind == Mode::kick)
        switchAt ("Adaptive EQ", "Находит ноту бочки и ставит под неё Depth и подавление гула.");
    else if (kind == Mode::toms)
        switchAt ("Auto Balance", "По каждому удару поддерживает тело или обертон тома и убирает долгий гул.");
    else if (kind == Mode::snare)
    {
        labels.push_back ({ "Sustain", 746, 108, 18 });
        const auto name = modeId (mode, "Sustain");
        watch (add<Fader> ({ 794, 87, 78, 30 }, parameter (name), "Sustain", ru (hintOf (mode, 4))), 4);
        watch (addNumber (name, "Sustain", ru (hintOf (mode, 4)), 903, 108, 16, 56), 4);
    }

    // пять крупных ручек
    const auto amountHint = ru ("Сила всей обработки. 0 - без обработки, 50 - основной звук.");
    const auto amount = modeId (mode, "Amount");
    main.push_back (&add<Dial> ({}, parameter (amount), "Amount", amountHint, Dial::amount(), juce::Point<float> (480, dialY), artwork));
    main.push_back (&addNumber (amount, "Amount", amountHint, 480, 475, 27, 140));
    labels.push_back ({ "AMOUNT", 482, 180, 17, colour::ink, juce::Justification::centred, true, 0.3f });

    for (int i = 0; i < 4; ++i)
    {
        const float x = dialX[static_cast<size_t> (i)];
        const auto name = modeId (mode, names[i]);
        const auto text = ru (hintOf (mode, i));
        auto& dial = add<Dial> ({}, parameter (name), names[i], text, Dial::macro (i), juce::Point<float> (x, dialY), artwork);
        auto& number = addNumber (name, names[i], text, x, 422, 20, 90);
        watch (dial, i);
        watch (number, i);
        main.push_back (&dial);
        main.push_back (&number);
        labels.push_back ({ names[i], x, 229, 19, colour::ink, juce::Justification::centred, true });
        if (kind == Mode::drumBus && i == 1)
            busPunch = &dial;
    }

    reductionMeter = &add<Meter> ({ 896, 174, 18, 294 }, Meter::Kind::reduction);
    reductionMeter->setTooltip (ru ("GR\nСколько сейчас убирает компрессор, а без него - приглушение резких частот. Весь столбик - 12 dB."));
    labels.push_back ({ "GR", 905, 493, 12.5f });
    if (hasLayers (mode))
        addLayerRow();
    else
    {
        labels.push_back ({ "Quality", 330, 572, 17, colour::dim });
        for (int i = 0; i < 2; ++i)
        {
            auto& button = add<Button> (i == 0 ? juce::Rectangle<int> (374, 550, 96, 34) : juce::Rectangle<int> (474, 550, 60, 34),
                                        i == 0 ? "Standard" : "High", Button::word (i == 0 ? "Standard" : "High", 17));
            button.setTooltip (ru ("Quality\nHigh точнее считает насыщение и контроль пиков, но больше нагружает процессор."));
            button.onClick = [this, i] { setChoice (id::quality, i); };
            qualities.emplace_back (&button, i);
        }
    }

    if (shownPanel() == Panel::graphs)
    {
        graphs = std::make_unique<Graphs> (processor);
        addAndMakeVisible (*graphs);
        graphs->setBounds (0, 640, Artwork::width, 196);
        std::vector<std::pair<int, std::unique_ptr<Node>>> nodes;
        // у томов полоса Depth есть только без Auto Balance: при нём точка скрывается сама
        auto manual = processor.settings();
        manual.autoBalance = false;
        for (const auto& band : Tone::points (manual, 70.0))
            if (band.macro >= 0)
            {
                auto node = std::make_unique<Node> (parameter (modeId (mode, names[band.macro])), names[band.macro],
                                                    ru (hintOf (mode, band.macro)));
                watch (*node, band.macro);
                nodes.emplace_back (band.macro, std::move (node));
            }
        graphs->setNodes (std::move (nodes));
    }
    else if (shownPanel() == Panel::layers)
    {
        layers = std::make_unique<LayerPanel> (processor, mode, [this] (int slot) { chooseFile (slot); });
        addAndMakeVisible (*layers);
        layers->setTopLeftPosition (0, 640);
    }
}

void Content::toggle (Panel wanted)
{
    panel = shownPanel() == wanted ? Panel::none : wanted;
    triggerAsyncUpdate();
}

// Kick и Snare: на месте Quality - сэмплы; Quality остаётся в меню по логотипу
void Content::addLayerRow()
{
    const bool open = shownPanel() == Panel::layers;
    layerButton = &add<Button> ({ 262, 546, 184, 40 }, "Layer", [this, open] (juce::Graphics& g, juce::Rectangle<float>, bool, bool over) {
        const auto tint = over ? juce::Colours::white : colour::ink;
        drawIcon (g, open ? Icon::up : Icon::down, { 8, 13, 14, 14 }, tint);
        drawText (g, "Layer", 34, 26, 18, tint, juce::Justification::centredLeft);
        for (size_t i = 0; i < lamps.size(); ++i)
        {
            const juce::Rectangle<float> lamp (101.0f + 24.0f * static_cast<float> (i), 15.5f, 9.0f, 9.0f);
            if (lamps[i] > 0)
                for (const float spread : { 5.0f, 3.5f, 2.0f })
                {
                    g.setColour (colour::glow.withAlpha (lamps[i] == 2 ? 0.2f : 0.1f));
                    g.fillEllipse (lamp.expanded (spread));
                }
            g.setColour (juce::Colour (0xff110e0c));
            g.fillEllipse (lamp.expanded (1.5f));
            g.setColour (lamps[i] == 2 ? juce::Colour (0xfffff3da) : lamps[i] == 1 ? colour::gold : juce::Colour (0xff5f5650));
            g.fillEllipse (lamp);
        }
    });
    layerButton->setTooltip (ru ("Layer\nСэмплы под живым звуком. Лампы - занятые слоты, вспышка - сэмпл прозвучал."));
    layerButton->onClick = [this] { toggle (Panel::layers); };
    for (int i = 0; i < LayerSettings::slots; ++i)
        plays[static_cast<size_t> (i)] = processor.engine().layersOf (static_cast<Mode> (mode)).plays (i);
    flash = {};

    const auto name = modeId (mode, "Layer");
    const auto text = ru ("Общая громкость сэмплов под живым звуком.");
    add<Fader> ({ 452, 551, 96, 30 }, parameter (name), "Layer", text);
    addNumber (name, "Layer", text, 594, 572, 16, 84);
}

// ---------------------------------------------------------------------------------------------

bool Content::isInterestedInFileDrag (const juce::StringArray& files)
{
    return hasLayers (mode) && overlay == nullptr
           && std::any_of (files.begin(), files.end(), [] (const auto& name) { return name.endsWithIgnoreCase (".wav"); });
}

void Content::fileDragMove (const juce::StringArray&, int, int y)
{
    if (layers != nullptr)
        layers->setTarget (LayerPanel::rowAt ({ 0, y - 640 }));
}

void Content::fileDragExit (const juce::StringArray&)
{
    if (layers != nullptr)
        layers->setTarget (-1);
}

void Content::filesDropped (const juce::StringArray& names, int, int y)
{
    fileDragExit (names);
    juce::Array<juce::File> files;
    for (const auto& name : names)
        files.add (juce::File (name));
    addFiles (files, layers == nullptr ? -1 : LayerPanel::rowAt ({ 0, y - 640 }));
}

void Content::addFiles (const juce::Array<juce::File>& files, int slot)
{
    juce::StringArray problems;
    int extra = 0, broken = -1;
    for (const auto& file : files)
    {
        // первый файл - в выбранную строку, остальные - по свободным слотам
        int place = std::exchange (slot, -1);
        for (int i = 0; place < 0 && i < LayerSettings::slots; ++i)
            if (processor.samples.slot (mode, i).file == nullptr)
                place = i;
        if (place < 0)
        {
            ++extra;
            continue;
        }
        juce::String error;
        if (auto sample = SampleFile::read (file, error))
        {
            // новый сэмпл в пустом слоте начинает с исходных настроек
            if (processor.samples.slot (mode, place).file == nullptr && ! processor.samples.canUndo (mode, place))
                for (const char* part : { "Level", "Pitch", "Offset", "Invert", "Mute" })
                {
                    auto& target = parameter (layerId (mode, place, part));
                    target.setValueNotifyingHost (target.getDefaultValue());
                }
            processor.samples.set (mode, place, std::move (sample));
        }
        else
        {
            problems.add (file.getFileName() + ": " + error);
            broken = place;
        }
    }
    if (extra > 0)
        problems.add ("All 3 slots are in use. Files not added: " + juce::String (extra) + ".");

    if (panel != Panel::layers)
        toggle (Panel::layers);
    if (! problems.isEmpty())
        // панель может ещё перестраиваться, а это закрыло бы сообщение
        juce::MessageManager::callAsync ([self = juce::Component::SafePointer<Content> (this), problems, broken] {
            if (self != nullptr)
            {
                Actions actions { { "Close", {} } };
                if (broken >= 0)
                    actions.emplace_back ("Choose another file", [self, broken] { self->chooseFile (broken); });
                self->showDialog ("Unable to load WAV", problems, std::move (actions));
            }
        });
}

void Content::chooseFile (int slot)
{
    chooser = std::make_unique<juce::FileChooser> ("Choose WAV", juce::File(), "*.wav");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::canSelectMultipleItems,
                          [self = juce::Component::SafePointer<Content> (this), slot] (const juce::FileChooser& done) {
                              if (self != nullptr && hasLayers (self->mode) && ! done.getResults().isEmpty())
                                  self->addFiles (done.getResults(), slot);
                          });
}

void Content::open (std::unique_ptr<Overlay> next)
{
    closeMenu();
    overlay = std::move (next);
    addAndMakeVisible (*overlay);
    overlay->setBounds (getLocalBounds());
}

void Content::addActions (Actions actions, int width, int y)
{
    int right = width - 24;
    for (size_t i = actions.size(); i-- > 0;)
    {
        const auto& [text, action] = actions[i];
        auto button = std::make_unique<Button> (text, pill (text, i + 1 == actions.size() && actions.size() > 1));
        button->onClick = [this, run = action] {
            const auto next = run;
            closeMenu();
            if (next)
                next();
        };
        const int size = juce::roundToInt (juce::GlyphArrangement::getStringWidth (font (15, Weight::regular), text)) + 36;
        overlay->addItem (std::move (button), { right - size, y, size, 36 });
        right -= size + 10;
    }
}

void Content::showDialog (const juce::String& title, const juce::StringArray& lines, Actions actions)
{
    const int height = 142 + 22 * lines.size();
    auto next = std::make_unique<Overlay> (juce::Rectangle<int> (230, 220, 500, height), [this] { closeMenu(); });
    next->onPaint = [title, lines] (juce::Graphics& g) {
        drawText (g, title, 24, 41, 20, colour::ink, juce::Justification::centredLeft);
        g.setColour (colour::dim);
        g.setFont (font (14, Weight::regular));
        for (int i = 0; i < lines.size(); ++i)
            g.drawText (lines[i], juce::Rectangle<float> (24.0f, 58.0f + 22.0f * static_cast<float> (i), 452.0f, 22.0f),
                        juce::Justification::centredLeft, true);
    };
    open (std::move (next));
    addActions (std::move (actions), 500, height - 58);
}

// первый запуск: пока режим не выбран, звук проходит без изменений
void Content::addPicker()
{
    labels.push_back ({ "Choose instrument", 46, 110, 22, colour::ink, juce::Justification::centredLeft });
    labels.push_back ({ "Select a channel", 480, 190, 24 });
    labels.push_back ({ "Audio passes through until a mode is selected", 480, 220, 15, colour::dim });
    const auto names = modeNames();
    for (int i = 0; i < names.size(); ++i)
    {
        const auto name = names[i];
        const auto icon = static_cast<Icon> (i);
        add<Button> ({ 150 + i % 4 * 170, 260 + i / 4 * 108, 150, 84 }, name,
                     [icon, name] (juce::Graphics& g, juce::Rectangle<float>, bool, bool over) {
                         const auto tint = over ? colour::gold : colour::ink;
                         drawIcon (g, icon, { 55, 4, 40, 40 }, tint);
                         drawText (g, name, 75, 67, 17, tint);
                     })
            .onClick = [this, i] { setChoice (id::mode, i + 1); };
    }
}

// ---------------------------------------------------------------------------------------------

void Content::openModes()
{
    open (std::make_unique<Overlay> (juce::Rectangle<int> (28, 136, 230, 366), [this] { closeMenu(); }));
    const auto names = modeNames();
    for (int i = 0; i < names.size(); ++i)
    {
        const auto name = names[i];
        const auto icon = static_cast<Icon> (i);
        auto button = std::make_unique<Button> (name, [icon, name] (juce::Graphics& g, juce::Rectangle<float> area, bool on, bool over) {
            if (over)
            {
                g.setColour (juce::Colour (0xff4a3824));
                g.fillRoundedRectangle (area, 5.0f);
            }
            const auto tint = on ? colour::gold : colour::ink;
            drawIcon (g, icon, { 16, 7, 28, 28 }, tint);
            drawText (g, name, 58, 26, 16, tint, juce::Justification::centredLeft);
        });
        button->setToggleState (i + 1 == mode, juce::dontSendNotification);
        button->onClick = [this, i] {
            closeMenu();
            setChoice (id::mode, i + 1);
        };
        overlay->addItem (std::move (button), { 8, 8 + 44 * i, 214, 42 });
    }
}

void Content::openMenu()
{
    open (std::make_unique<Overlay> (juce::Rectangle<int> (290, 190, 380, 252), [this] { closeMenu(); }));
    const auto choice = [this] (const juce::String& text, bool on, juce::Rectangle<int> place, std::function<void()> action) {
        auto button = std::make_unique<Button> (text, pill (text));
        button->setToggleState (on, juce::dontSendNotification);
        button->onClick = [this, action = std::move (action)] {
            // действие меняет окно, поэтому сначала закрывается меню
            const auto run = action;
            closeMenu();
            run();
        };
        overlay->addItem (std::move (button), place);
    };

    const int quality = juce::roundToInt (state.getRawParameterValue (id::quality)->load());
    choice ("Standard", quality == 0, { 160, 72, 104, 36 }, [this] { setChoice (id::quality, 0); });
    choice ("High", quality == 1, { 272, 72, 84, 36 }, [this] { setChoice (id::quality, 1); });
    int x = 100;
    for (const int percent : { 75, 100, 125, 150, 200 })
    {
        choice (juce::String (percent) + "%", std::abs (currentScale() * 100.0f - static_cast<float> (percent)) < 0.6f, { x, 118, 48, 36 },
                [this, percent] { onScale (static_cast<float> (percent) / 100.0f); });
        x += 52;
    }

    auto& updates = *processor.updates;
    auto daily = std::make_unique<Button> ("Check daily", pill ("Daily"));
    daily->setClickingTogglesState (true);
    daily->setToggleState (updates.daily(), juce::dontSendNotification);
    daily->setTooltip (ru ("Daily\nРаз в сутки проверять новую версию на GitHub. О вас ничего не передаётся."));
    daily->onClick = [&updates, button = daily.get()] { updates.setDaily (button->getToggleState()); };
    overlay->addItem (std::move (daily), { 160, 164, 72, 36 });
    choice (updateReady ? "Show update" : "Check now", false, { 240, 164, 116, 36 }, [this] {
        if (! updateReady)
            processor.updates->check();
        openUpdate();
    });

    overlay->onPaint = [] (juce::Graphics& g) {
        const auto left = juce::Justification::centredLeft;
        drawText (g, "Drum/IT", 24, 41, 20, colour::ink, left);
        g.setColour (colour::rule);
        g.fillRect (24.0f, 58.0f, 332.0f, 1.0f);
        drawText (g, "Quality", 24, 95, 15, colour::ink, left);
        drawText (g, "Size", 24, 141, 15, colour::ink, left);
        drawText (g, "Updates", 24, 187, 15, colour::ink, left);
        drawText (g, "Miligany, " DRUMIT_VERSION, 24, 231, 15, colour::dim, left);
    };
}

void Content::openUpdate()
{
    using Stage = Updates::Stage;
    auto& updates = *processor.updates;
    const auto now = updates.status();
    const auto page = [link = now.release.page.isNotEmpty() ? now.release.page : juce::String ("https://github.com/iKonan-ru/drum-it/releases")] {
        juce::URL (link).launchInDefaultBrowser();
    };
    switch (now.stage)
    {
        case Stage::idle:
        case Stage::checking:
            showDialog ("Checking for updates", { "Asking GitHub for the latest version." }, { { "Close", {} } });
            break;
        case Stage::latest:
            showDialog ("Drum/IT is up to date", { "Installed " DRUMIT_VERSION "." }, { { "Close", {} } });
            break;
        case Stage::found:
            showDialog ("Update available", { "Installed " DRUMIT_VERSION ", available " + now.release.version + ".",
                                              "The new version starts working after the DAW is restarted." },
                        { { "Later", {} }, { "What's new", page }, { "Update", [this] {
                                                                        processor.updates->install();
                                                                        openUpdate();
                                                                    } } });
            break;
        case Stage::downloading:
        {
            showDialog ("Installing " + now.release.version, { {}, {} }, { { "Cancel", [&updates] { updates.cancel(); } } });
            overlay->onPaint = [words = overlay->onPaint, part = now.progress] (juce::Graphics& g) {
                words (g);
                g.setColour (juce::Colour (0xff110e0c));
                g.fillRoundedRectangle (24.0f, 76.0f, 452.0f, 6.0f, 3.0f);
                g.setColour (colour::gold);
                g.fillRoundedRectangle (24.0f, 76.0f, juce::jmax (6.0f, 452.0f * part), 6.0f, 3.0f);
            };
            break;
        }
        case Stage::installed:
            showDialog ("Update installed", { "Restart the DAW to use Drum/IT " + now.release.version + "." }, { { "Close", {} } });
            break;
        case Stage::manual:
            showDialog ("Update downloaded", { "The plugin folder is protected, so the files were not replaced:",
                                               updates.installedAt().getParentDirectory().getFullPathName(),
                                               "Close the DAW and copy the new DrumIT.vst3 there." },
                        { { "Close", {} }, { "Show file", [file = now.file] { file.revealToUser(); } } });
            break;
        case Stage::failed:
            showDialog ("Update failed", { now.problem }, { { "Close", {} }, { "Open release page", page } });
            break;
    }
    overlay->aboutUpdate = true;
}

// ---------------------------------------------------------------------------------------------

void Content::addPresets()
{
    presetName = &add<Button> ({ 374, 12, 203, 38 }, "Presets", [this] (juce::Graphics& g, juce::Rectangle<float> area, bool, bool over) {
        const bool none = shownPreset.isEmpty();
        g.setColour (over ? juce::Colours::white : none ? colour::dim : colour::ink);
        g.setFont (font (18, thin (g)));
        g.drawText (none ? juce::String ("Presets") : shownPreset, area, juce::Justification::centred, true);
    });
    presetName->onClick = [this] { openPresets(); };
    shownPreset = mode == 0 ? juce::String() : processor.presets.name (mode);
    if (mode == 0)
        return;

    const auto icon = [this] (int x, Icon which, float size, const char* name, const char* hint) -> Button& {
        auto& button = add<Button> ({ x, 12, 38, 38 }, name, Button::icon (which, size));
        button.setTooltip (juce::String (name) + "\n" + ru (hint));
        return button;
    };
    icon (332, Icon::previous, 18, "Previous preset", "Предыдущий пресет этого режима.").onClick = [this] { stepPreset (-1); };
    icon (582, Icon::next, 18, "Next preset", "Следующий пресет этого режима.").onClick = [this] { stepPreset (1); };
    icon (642, Icon::save, 21, "Save preset", "Сохранить все настройки режима вместе с сэмплами.").onClick = [this] { openPresetName (mode, {}); };
}

void Content::openPresets()
{
    constexpr int row = 38, width = 300, most = 11;
    // Viewport удаляет содержимое сам, а оно - свои кнопки
    struct List final : juce::Component
    {
        std::vector<std::unique_ptr<Button>> buttons;
        void put (std::unique_ptr<Button> button, juce::Rectangle<int> place)
        {
            addAndMakeVisible (*button);
            button->setBounds (place);
            buttons.push_back (std::move (button));
        }
    };
    auto list = std::make_unique<List>();
    const auto later = [this] (std::function<void()> action) {
        return [this, action = std::move (action)] {
            const auto run = action;
            closeMenu();
            run();
        };
    };

    // сначала пресеты открытого режима
    int y = 0;
    for (int step = 0; step <= modeNames().size(); ++step)
    {
        const int each = step == 0 ? mode : step;
        if (each == 0 || (step > 0 && step == mode))
            continue;
        for (const auto& file : Presets::list (each))
        {
            const auto name = file.getFileNameWithoutExtension();
            auto button = std::make_unique<Button> (name, [name, picture = static_cast<Icon> (each - 1)] (juce::Graphics& g, juce::Rectangle<float> area, bool on, bool over) {
                if (over)
                {
                    g.setColour (juce::Colour (0xff4a3824));
                    g.fillRoundedRectangle (area, 5.0f);
                }
                const auto tint = on ? colour::gold : colour::ink;
                drawIcon (g, picture, { 10, 8, 22, 22 }, tint);
                g.setColour (tint);
                g.setFont (font (16, thin (g)));
                g.drawText (name, area.withTrimmedLeft (44).withTrimmedRight (74), juce::Justification::centredLeft, true);
            });
            button->setToggleState (each == mode && name == processor.presets.name (mode), juce::dontSendNotification);
            button->onClick = later ([this, file] { loadPreset (file); });
            list->put (std::move (button), { 0, y, width - 16, row });

            const auto icon = [&] (int x, Icon which, const char* title, const char* hint, std::function<void()> action) {
                auto made = std::make_unique<Button> (title, Button::icon (which, 17));
                made->setTooltip (juce::String (title) + "\n" + ru (hint));
                made->onClick = later (std::move (action));
                list->put (std::move (made), { x, y + 3, 32, 32 });
            };
            icon (width - 88, Icon::rename, "Rename", "Дать пресету другое имя.", [this, each, file] { openPresetName (each, file); });
            icon (width - 54, Icon::remove, "Delete", "Убрать пресет в корзину.", [this, each, file] {
                if (const auto problem = processor.presets.remove (each, file); problem.isNotEmpty())
                    showDialog ("Unable to delete the preset", { problem }, { { "Close", {} } });
                else
                    openPresets();
            });
            y += row;
        }
    }
    const bool empty = y == 0;
    const int shownRows = juce::jmax (row, juce::jmin (y, most * row));
    list->setSize (width - 16, juce::jmax (1, y));

    open (std::make_unique<Overlay> (juce::Rectangle<int> (326, 58, width, shownRows + 16 + 46), [this] { closeMenu(); }));
    overlay->onPaint = [empty, shownRows] (juce::Graphics& g) {
        if (empty)
            drawText (g, "No presets yet", 24, 32, 15, colour::dim, juce::Justification::centredLeft);
        g.setColour (colour::rule);
        g.fillRect (18.0f, static_cast<float> (shownRows) + 12.0f, static_cast<float> (width) - 36.0f, 1.0f);
    };
    auto view = std::make_unique<juce::Viewport>();
    view->setScrollBarsShown (y > shownRows, false);
    view->setScrollBarThickness (6);
    view->getVerticalScrollBar().setColour (juce::ScrollBar::thumbColourId, colour::rule);
    view->setViewedComponent (list.release(), true);
    if (! empty)
        overlay->addItem (std::move (view), { 8, 8, width - 16, shownRows });
    auto place = std::make_unique<Button> ("Show folder", Button::word ("Show folder", 15));
    place->setTooltip (ru ("Show folder\nФайлы пресетов. Их можно скопировать на другой компьютер в такую же папку."));
    place->onClick = later ([this] {
        const auto folder = Presets::folder (juce::jmax (1, mode));
        folder.createDirectory();
        folder.startAsProcess();
    });
    overlay->addItem (std::move (place), { 12, shownRows + 16, 110, 38 });
}

void Content::openPresetName (int presetMode, const juce::File& file)
{
    const bool saving = file == juce::File();
    const auto current = saving ? processor.presets.name (presetMode) : file.getFileNameWithoutExtension();
    open (std::make_unique<Overlay> (juce::Rectangle<int> (290, 190, 380, 190), [this] { closeMenu(); }));

    auto made = std::make_unique<juce::TextEditor> ("Preset name");
    auto* editor = made.get();
    editor->setFont (font (16, Weight::regular));
    editor->setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff110f0e));
    editor->setColour (juce::TextEditor::outlineColourId, juce::Colour (0xff110f0e));
    editor->setColour (juce::TextEditor::focusedOutlineColourId, juce::Colour (0xff95887b));
    editor->setColour (juce::TextEditor::highlightColourId, juce::Colour (0xff5a3c1d));
    editor->setColour (juce::CaretComponent::caretColourId, colour::gold);
    editor->applyColourToAllText (colour::ink);
    editor->setInputRestrictions (60);
    editor->setIndents (12, 9);
    editor->setText (current, false);
    overlay->addItem (std::move (made), { 24, 66, 332, 38 });

    // занятое имя: при сохранении - предупредить, при переименовании - отказать
    const auto taken = [presetMode, current, editor] {
        const auto name = Presets::cleanName (editor->getText());
        return ! name.equalsIgnoreCase (current) && Presets::file (presetMode, name).exists();
    };
    overlay->onPaint = [saving, taken] (juce::Graphics& g) {
        drawText (g, saving ? "Save preset" : "Rename preset", 24, 41, 20, colour::ink, juce::Justification::centredLeft);
        if (taken())
            drawText (g, saving ? "This name is taken, the old preset will be replaced" : "This name is taken", 24, 126, 13.5f,
                      colour::gold, juce::Justification::centredLeft);
    };
    const std::function<void()> finish = [this, saving, taken, editor, presetMode, file] {
        const auto name = Presets::cleanName (editor->getText());
        if (name.isEmpty() || (! saving && taken()))
            return;
        const auto problem = saving ? processor.presets.save (presetMode, name) : processor.presets.rename (presetMode, file, name);
        closeMenu();
        if (problem.isNotEmpty())
            showDialog (saving ? "Unable to save the preset" : "Unable to rename the preset", { problem }, { { "Close", {} } });
    };
    editor->onTextChange = [this] { overlay->repaint(); };
    editor->onReturnKey = finish;
    editor->onEscapeKey = [this] { closeMenu(); };

    auto cancel = std::make_unique<Button> ("Cancel", pill ("Cancel"));
    cancel->onClick = [this] { closeMenu(); };
    overlay->addItem (std::move (cancel), { 178, 134, 86, 36 });
    const juce::String word = saving ? "Save" : "Rename";
    auto done = std::make_unique<Button> (word, pill (word, true));
    done->onClick = finish;
    overlay->addItem (std::move (done), { 274, 134, 82, 36 });
    editor->grabKeyboardFocus();
    editor->selectAll();
}

void Content::loadPreset (const juce::File& file)
{
    if (const auto problem = processor.presets.load (file); problem.isNotEmpty())
        showDialog ("Unable to load the preset", { file.getFileName() + ": " + problem }, { { "Close", {} } });
}

void Content::stepPreset (int by)
{
    const auto files = Presets::list (mode);
    if (files.isEmpty())
        return openPresets();
    int now = -1;
    for (int i = 0; i < files.size(); ++i)
        if (files[i].getFileNameWithoutExtension() == processor.presets.name (mode))
            now = i;
    // пресет ещё не выбран: вперёд - первый, назад - последний
    const int wanted = now < 0 ? (by > 0 ? 0 : files.size() - 1) : (now + by + files.size()) % files.size();
    loadPreset (files[wanted]);
}

void Content::closeMenu()
{
    // кнопка меню сейчас ещё выполняется, поэтому удаляется чуть позже
    if (overlay == nullptr)
        return;
    overlay->setVisible (false);
    juce::MessageManager::callAsync ([old = std::shared_ptr<Overlay> (std::move (overlay))] {});
}

// ---------------------------------------------------------------------------------------------

void Content::refresh()
{
    shown = processor.settings();
    for (auto* component : main)
        component->setAlpha (shown.bypass ? 0.42f : 1.0f);
    for (auto& [button, index] : characters)
        button->setToggleState (index == shown.character, juce::dontSendNotification);
    for (auto& [button, index] : qualities)
        button->setToggleState ((index == 1) == shown.highQuality, juce::dontSendNotification);
    if (busPunch != nullptr)
    {
        busPunch->setEnabled (shown.macros[0] > 0.0f);
        busPunch->repaint();
    }
}

void Content::update (float seconds)
{
    const auto toDb = [] (float gain) { return juce::Decibels::gainToDecibels (gain, -100.0f); };
    const float input = toDb (processor.monitor.inputPeak.exchange (0.0f));
    inputMeter->update (input, seconds);
    outputMeter->update (toDb (processor.monitor.outputPeak.exchange (0.0f)), seconds);

    const float hit = processor.engine().hitLevelDb();
    inputMeter->setTooltip (ru ("In\nПики на входе после Input. Красная лампа - выше 0 dBFS, щелчок её гасит.")
                            + (juce::exactlyEqual (hit, 0.0f) ? juce::String() : ru (" Обычный удар на дорожке ") + withMinus (juce::String (hit, 0)) + ru (" dBFS, обработка подстроена под него.")));
    if (reductionMeter != nullptr)
        reductionMeter->update (processor.engine().reductionDb(), seconds);

    // обновление
    auto& updates = *processor.updates;
    if (std::exchange (updateChange, updates.change()) != updates.change())
    {
        const auto status = updates.status();
        updateReady = updateWaits (status.stage);
        logo->setTooltip (updateReady ? "Drum/IT " + status.release.version + "\n" + ru ("Есть новая версия.") : juce::String());
        logo->repaint();
        if (overlay != nullptr && overlay->aboutUpdate)
            openUpdate();
        else if (overlay == nullptr && updates.announce())
            openUpdate();
    }
    if (const auto name = mode == 0 ? juce::String() : processor.presets.name (mode); std::exchange (shownPreset, name) != name)
        presetName->repaint();

    const auto now = processor.settings();
    const auto text = mode == 0 || ! now.autoGain || now.bypass
                          ? juce::String ("off")
                          : withMinus (juce::String (now.amount > 0.0f ? processor.engine().autoGainDb() : 0.0f, 1)) + " dB";
    if (std::exchange (gainText, text) != text)
        repaint (708, 568, 60, 30);

    if (now != shown)
    {
        const bool redraw = now.bypass != shown.bypass || now.character != shown.character;
        refresh();
        if (redraw)
            repaint();
    }
    if (graphs != nullptr)
        graphs->update (seconds);
    if (layers != nullptr)
        layers->update();
    if (layerButton != nullptr)
    {
        const auto& player = processor.engine().layersOf (static_cast<Mode> (mode));
        const auto& slots = now.layers.slot;
        const bool anySolo = std::any_of (slots.begin(), slots.end(), [] (const auto& s) { return s.solo && ! s.mute; });
        for (size_t i = 0; i < lamps.size(); ++i)
        {
            const int count = player.plays (static_cast<int> (i));
            flash[i] = std::exchange (plays[i], count) != count ? 0.11f : juce::jmax (0.0f, flash[i] - seconds);
            const bool ready = processor.samples.slot (mode, static_cast<int> (i)).file != nullptr && ! slots[i].mute && (! anySolo || slots[i].solo);
            const int lamp = flash[i] > 0.0f ? 2 : ready ? 1 : 0;
            if (std::exchange (lamps[i], lamp) != lamp)
                layerButton->repaint();
        }
    }
}

void Content::timerCallback()
{
    stopTimer();
    artwork.load (wantedScale);
    repaint();
}

void Content::paint (juce::Graphics& g)
{
    const float scale = pixelScale (g);
    if (artwork.scale() <= 0.0f)
        artwork.load (scale);
    else if (! juce::approximatelyEqual (juce::jlimit (0.5f, 4.0f, scale), artwork.scale()))
    {
        // пока окно тянут за угол, прежняя картинка растягивается
        wantedScale = scale;
        startTimer (150);
    }

    const auto image = juce::AffineTransform::scale (1.0f / artwork.scale());
    g.drawImageTransformed (artwork.body, image);
    if (mode == 0 || shown.bypass)
    {
        const juce::Graphics::ScopedSaveState saved (g);
        g.reduceClipRegion (0, 143, Artwork::width, 361);
        g.setOpacity (mode == 0 ? 1.0f : 0.6f);
        g.drawImageTransformed (artwork.plain, image);
    }

    g.setColour (colour::rule);
    for (const float y : { 62.0f, 142.0f, 504.0f })
        g.fillRect (24.0f, y, 912.0f, 1.0f);
    for (const float x : { 241.0f, 742.0f })
        g.fillRect (x, 14.0f, 1.0f, 33.0f);
    for (const float x : { 197.0f, 640.0f, 764.0f })
        g.fillRect (x, 543.0f, 1.0f, 47.0f);

    for (const auto& label : labels)
        drawText (g, label.text, label.x, label.y, label.size,
                  label.main && shown.bypass ? label.colour.withMultipliedAlpha (0.42f) : label.colour, label.place, label.spacing);
    drawText (g, "In", 28, 493, 12.5f, colour::ink);
    drawText (g, gainText, 711, 588, 12.5f, colour::dim, juce::Justification::centredLeft);

    if (! characters.empty())
    {
        const juce::Rectangle<float> line (307.0f + 126.0f * static_cast<float> (shown.character), 118.0f, 94.0f, 2.0f);
        g.setColour (colour::glow.withAlpha (0.06f));
        for (const float spread : { 4.0f, 3.0f, 2.0f, 1.0f })
            g.fillRoundedRectangle (line.expanded (spread), 1.0f + spread);
        g.setColour (colour::gold);
        g.fillRect (line);
    }
}

// ---------------------------------------------------------------------------------------------

Editor::Editor (Processor& p) : juce::AudioProcessorEditor (p), options (settingsPlace (".settings"))
{
    setLookAndFeel (&look);
    setOpaque (true);
    const float start = juce::jlimit (0.75f, 2.0f, static_cast<float> (options.getDoubleValue ("scale", 1.0)));

    // до панели Layer хранилось только "графики открыты"
    const int open = options.getIntValue ("panel", options.getBoolValue ("graphs", true) ? 1 : 0);
    content = std::make_unique<Content> (
        p, static_cast<Panel> (juce::jlimit (0, 2, open)),
        [this] (Panel panel) {
            options.setValue ("panel", static_cast<int> (panel));
            if (content != nullptr && content->getHeight() != shownHeight)
                fit (scale());
        },
        [this] (float wanted) { fit (wanted); }, [this] { return scale(); });
    addAndMakeVisible (*content);
    setResizable (true, true);
    fit (start);
    p.updates->checkIfDue();

    frames = std::make_unique<juce::VBlankAttachment> (this, [this] (double now) {
        const auto seconds = static_cast<float> (juce::jlimit (0.0, 0.1, now - std::exchange (lastFrame, now)));
        content->update (seconds);
    });
}

Editor::~Editor()
{
    frames.reset();
    options.saveIfNeeded();
    content.reset();
    setLookAndFeel (nullptr);
}

void Editor::fit (float wanted)
{
    // пропорции зависят от открытой панели
    shownHeight = content->getHeight();
    const auto side = [] (int points, float by) { return juce::roundToInt (static_cast<float> (points) * by); };
    getConstrainer()->setFixedAspectRatio (static_cast<double> (Artwork::width) / shownHeight);
    getConstrainer()->setSizeLimits (side (Artwork::width, 0.75f), side (shownHeight, 0.75f), side (Artwork::width, 2.0f),
                                     side (shownHeight, 2.0f));
    setSize (side (Artwork::width, wanted), side (shownHeight, wanted));
}

void Editor::resized()
{
    if (content == nullptr || getWidth() == 0)
        return;
    content->setTransform (juce::AffineTransform::scale (scale()));
    options.setValue ("scale", static_cast<double> (scale()));
}

} // namespace drumit::ui
