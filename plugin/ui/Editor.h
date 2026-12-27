#pragma once

#include "Graphs.h"
#include "LayerPanel.h"

namespace drumit::ui
{

// Меню поверх окна: затемнение и панель с кнопками; щелчок мимо закрывает
class Overlay final : public juce::Component
{
public:
    Overlay (juce::Rectangle<int> panel, std::function<void()> close);
    void addItem (std::unique_ptr<juce::Component>, juce::Rectangle<int> inPanel);
    std::function<void (juce::Graphics&)> onPaint; // надписи, координаты - от угла панели
    bool aboutUpdate = false;                      // перерисовать при смене состояния обновления
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    juce::Rectangle<int> panel;
    std::function<void()> close;
    std::vector<std::unique_ptr<juce::Component>> items;
};

// что открыто снизу; порядок хранится в настройках окна
enum class Panel { none, graphs, layers };

// Всё окно в точках макета 960x640, 960x836 или 960x908; размер на экране задаёт Editor
class Content final : public juce::Component, public juce::FileDragAndDropTarget, private juce::AsyncUpdater, private juce::Timer
{
public:
    // onPanel - сменилась панель, onScale - размер окна
    Content (Processor&, Panel, std::function<void (Panel)> onPanel, std::function<void (float)> onScale,
             std::function<float()> scale);
    ~Content() override;

    // панель, которую можно показать в этом режиме: до выбора режима - никакой, вместо Layer - графики
    Panel shownPanel() const { return mode == 0 ? Panel::none : panel == Panel::layers && ! hasLayers (mode) ? Panel::graphs : panel; }
    int wantedHeight() const { return 640 + (shownPanel() == Panel::graphs ? 196 : shownPanel() == Panel::layers ? LayerPanel::height : 0); }

    void update (float seconds);
    void paint (juce::Graphics&) override;

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragMove (const juce::StringArray&, int x, int y) override;
    void fileDragExit (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int x, int y) override;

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
    void addLayerRow();
    void toggle (Panel);
    // slot -1 - первый свободный
    void addFiles (const juce::Array<juce::File>&, int slot);
    void chooseFile (int slot);
    // последняя кнопка - главная; окно закрывается перед действием
    using Actions = std::vector<std::pair<juce::String, std::function<void()>>>;
    void showDialog (const juce::String& title, const juce::StringArray& lines, Actions);
    void addActions (Actions, int width, int y);
    void open (std::unique_ptr<Overlay>);
    void addPresets();
    void openPresets();
    // file пуст - сохранить текущие настройки, иначе - переименовать пресет
    void openPresetName (int presetMode, const juce::File& file);
    void loadPreset (const juce::File&);
    void stepPreset (int by);
    void openUpdate();
    static bool updateWaits (Updates::Stage stage) { return stage == Updates::Stage::found || stage == Updates::Stage::installed || stage == Updates::Stage::manual; }
    void refresh(); // состояния кнопок и гашение
    void openModes();
    void openMenu();
    void closeMenu();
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
    Panel panel;
    std::function<void (Panel)> onPanel;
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
    std::unique_ptr<LayerPanel> layers;
    Button* layerButton = nullptr;
    // лампы слотов: 0 - пусто или заглушен, 1 - готов, 2 - только что прозвучал
    std::array<int, LayerSettings::slots> lamps {}, plays {};
    std::array<float, LayerSettings::slots> flash {};
    std::unique_ptr<juce::FileChooser> chooser;
    int updateChange = -1;
    bool updateReady = false; // огонёк у логотипа
    Button* logo = nullptr;
    Button* presetName = nullptr;
    juce::String shownPreset;
    std::unique_ptr<Overlay> overlay;
    juce::String gainText;
    Settings shown;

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
