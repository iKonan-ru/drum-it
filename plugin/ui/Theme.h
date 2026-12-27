#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace drumit::ui
{

namespace colour
{
inline const juce::Colour ink { 0xfff7ecdb }, gold { 0xffffdb98 }, dim { 0xffb9aea2 }, rule { 0x9995887b },
    glow { 0xffffaf49 };
} // namespace colour

enum class Weight { light, regular, bold };

// режимы идут в порядке drumit::Mode без None
enum class Icon { kick, snare, hiHat, toms, overheads, room, percussion, drumBus, link, power, down, graph,
                  up, play, align, polarity, mute, solo, remove, plus, undo,
                  previous, next, save, rename };

juce::String ru (const char* text);
juce::Font font (float size, Weight weight, float spacing = 0.02f);
// физических пикселей на точку окна: масштаб окна, системы и DAW вместе
float pixelScale (juce::Graphics& g);
// на экранах обычной плотности тонкий шрифт читается плохо
Weight thin (juce::Graphics& g);
// y - как в макете: середина строки на 5 точек выше
void drawText (juce::Graphics& g, const juce::String& text, float x, float y, float size, juce::Colour colour,
               juce::Justification place = juce::Justification::centred, float spacing = 0.02f);
// знак минуса вместо дефиса
juce::String withMinus (const juce::String& number);
void drawIcon (juce::Graphics& g, Icon icon, juce::Rectangle<float> area, juce::Colour colour);
void drawLogo (juce::Graphics& g, juce::Point<float> at);

// подсказки: первая строка - название и значение; уголок растягивания
class LookAndFeel final : public juce::LookAndFeel_V4
{
public:
    juce::Rectangle<int> getTooltipBounds (const juce::String&, juce::Point<int>, juce::Rectangle<int>) override;
    void drawTooltip (juce::Graphics&, const juce::String&, int, int) override;
    void drawCornerResizer (juce::Graphics&, int, int, bool, bool) override;
};

} // namespace drumit::ui
