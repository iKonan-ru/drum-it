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

// Последние удары и линия Threshold: видно, какие запустят сэмплы, а какие нет. Линию тянут прямо по ударам.
class HitView final : public Control
{
public:
    HitView (juce::RangedAudioParameter&, juce::String title, juce::String hint, HitTrace&);
    void update();
    void paint (juce::Graphics&) override;
    double valueToProportionOfLength (double db) override;
    double proportionOfLengthToValue (double part) override;

private:
    static constexpr size_t shown = 440; // 4,4 с
    float heightOf (float db) const;

    HitTrace& trace;
    std::array<HitTrace::Moment, shown> moments {}; // по кругу, next - самый старый
    size_t next = 0;
    int quiet = 0;
    bool heard = false;
};

// Панель Layer под окном: удары с порогом, общие настройки запуска и три слота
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
    HitView hits;
    std::function<void (int)> choose;
    std::vector<std::unique_ptr<juce::Component>> widgets;
    std::vector<std::unique_ptr<juce::ButtonParameterAttachment>> toggles;
    std::array<WaveView*, LayerSettings::slots> waves {};
    std::array<Button*, LayerSettings::slots> solos {}, polarities {};
    std::array<int, LayerSettings::slots> sides {}; // показанная полярность
};

} // namespace drumit::ui
