#pragma once

#include "Graphs.h"

namespace drumit::ui
{

// Меню поверх окна: затемнение и панель с кнопками; щелчок мимо закрывает
class Overlay final : public juce::Component
{
public:
    Overlay (juce::Rectangle<int> panel, std::function<void()> close);
    void addButton (std::unique_ptr<Button>, juce::Rectangle<int> inPanel);
    std::function<void (juce::Graphics&)> onPaint; // надписи, координаты - от угла панели
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    juce::Rectangle<int> panel;
    std::function<void()> close;
    std::vector<std::unique_ptr<Button>> buttons;
};

// Всё окно в точках макета 960x640 или 960x836; размер на экране задаёт Editor
class Content final : public juce::Component, private juce::AsyncUpdater, private juce::Timer
{
public:
    // onGraphs - открыть или закрыть графики, onScale - размер окна
    Content (Processor&, bool graphs, std::function<void (bool)> onGraphs, std::function<void (float)> onScale,
             std::function<float()> scale);
    ~Content() override;

    static int heightWith (bool graphs) { return graphs ? 836 : 640; }
    // графики видны только после выбора режима
    int wantedHeight() const { return heightWith (graphsOn && mode > 0); }

    void update (float seconds);
    void paint (juce::Graphics&) override;

private:
    struct Label
    {
        juce::String text;
        float x, y, size;
        juce::Colour colour = colour::ink;
        juce::Justification place = juce::Justification::centred;
        bool main = false; // гаснет при Bypass
        float spacing = 0.02f;
    };

    void handleAsyncUpdate() override; // перестроить под режим
    void timerCallback() override;     // размер окна перестал меняться: картинки под новые пиксели
    void addCommon();
    void addMode();
    void addPicker();
    void addQuality (juce::Component& parent, int x, int y, bool panel);
    void refresh(); // состояния кнопок и гашение
    void openModes();
    void openMenu();
    void closeMenu();
    void updateLevelHint (float peakDb, float seconds);
    void setChoice (const juce::String& id, int index);

    juce::RangedAudioParameter& parameter (const juce::String& id) const;
    template <typename Type, typename... Arguments>
    Type& add (juce::Rectangle<int> bounds, Arguments&&...);
    Number& addNumber (const juce::String& id, const juce::String& title, const juce::String& hint, float x, float y, float size, int width);
    Button& addToggle (const juce::String& id, juce::Rectangle<int> bounds, Button::Paint, const juce::String& tooltip);
    void watch (Control&, int macro);
    juce::String effect (int macro) const;

    Processor& processor;
    juce::AudioProcessorValueTreeState& state;
    int mode = 0;
    bool graphsOn;
    std::function<void (bool)> onGraphs;
    std::function<void (float)> onScale;
    std::function<float()> currentScale;

    Artwork artwork;
    float wantedScale = 0.0f;
    std::vector<Label> labels;
    std::vector<std::unique_ptr<juce::Component>> widgets;
    std::vector<std::unique_ptr<juce::ButtonParameterAttachment>> toggles;
    std::vector<juce::Component*> main;             // гаснут при Bypass
    std::vector<std::pair<Button*, int>> characters, qualities;
    juce::Component* busPunch = nullptr;            // Punch не работает, пока Glue на нуле
    Meter* inputMeter = nullptr;
    Meter* outputMeter = nullptr;
    Meter* reductionMeter = nullptr;
    std::unique_ptr<Graphs> graphs;
    std::unique_ptr<Overlay> overlay;
    juce::String gainText;
    Settings shown;
    float hintPeak = -100.0f, hintAge = 0.0f;
    int hint = 0; // -1 тихо, 1 громко

    juce::TooltipWindow tooltips { this, 550 };
    std::unique_ptr<juce::ParameterAttachment> modeWatch;
};

class Editor final : public juce::AudioProcessorEditor
{
public:
    explicit Editor (Processor&);
    ~Editor() override;
    void resized() override;
    void paint (juce::Graphics&) override {}

private:
    void fit (float scale);
    float scale() const { return static_cast<float> (getWidth()) / static_cast<float> (Artwork::width); }

    LookAndFeel look;
    juce::PropertiesFile options;
    std::unique_ptr<Content> content;
    int shownHeight = 0;
    double lastFrame = 0.0;
    std::unique_ptr<juce::VBlankAttachment> frames;
};

} // namespace drumit::ui
