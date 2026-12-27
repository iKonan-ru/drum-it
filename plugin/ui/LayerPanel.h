#pragma once

#include "../Processor.h"
#include "Controls.h"

namespace drumit::ui
{

// Волна сэмпла и маркер начала атаки: точка маркера совпадает с ударом
class WaveView final : public juce::Component, public juce::TooltipClient
{
public:
    WaveView (Samples&, int mode, int slot);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    juce::String getTooltip() override;
    void findAttack();
    bool muted = false;

private:
    void moveTo (double ms);

    Samples& samples;
    int mode, slot;
    std::shared_ptr<const SampleFile> file;
    double shownMs = 1.0, dragFrom = 0.0;
    juce::Path wave;
};

// Панель Sample Layers под окном: три слота и общие настройки запуска
class LayerPanel final : public juce::Component
{
public:
    static constexpr int height = 268;

    LayerPanel (Processor&, int mode, std::function<void (int slot)> choose);

    // строка под точкой панели, -1 - мимо
    static int rowAt (juce::Point<int>);
    void setTarget (int slot); // над этой строкой держат файл
    void update();
    void paint (juce::Graphics&) override;

private:
    void build();
    juce::RangedAudioParameter& parameter (const juce::String& id) const;
    Button& button (juce::Rectangle<int>, const char* name, Button::Paint, const char* hint);

    Processor& processor;
    int mode, version = -1, target = -1;
    std::function<void (int)> choose;
    std::vector<std::unique_ptr<juce::Component>> widgets;
    std::vector<std::unique_ptr<juce::ButtonParameterAttachment>> toggles;
    std::array<WaveView*, LayerSettings::slots> waves {};
    std::array<Button*, LayerSettings::slots> solos {}, polarities {};
    std::array<int, LayerSettings::slots> sides {}; // показанная полярность
};

} // namespace drumit::ui
