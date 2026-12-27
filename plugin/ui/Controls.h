#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "Artwork.h"
#include "Theme.h"

namespace drumit::ui
{

// Любой регулятор окна: мышь, колесо, двойной щелчок и связь с параметром - от juce::Slider,
// каждый вид рисует себя сам
class Control : public juce::Slider
{
public:
    Control (juce::RangedAudioParameter& parameter, juce::String title, juce::String hint);

    juce::String valueText();
    juce::String getTooltip() override;

    std::function<juce::String()> effect;             // добавка к подсказке: действующее значение
    std::function<void (bool over)> onHover;          // указатель на регуляторе
    std::function<void (double before, double after)> onUserChange; // изменил человек, а не DAW

    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void valueChanged() override;

protected:
    bool over = false;

private:
    juce::RangedAudioParameter& parameter;
    juce::String heading, about;
    bool byUser = false;
    double last = 0.0;
    std::unique_ptr<juce::SliderParameterAttachment> attachment;
};

// Круглая ручка со шкалой. Перерисовывается целиком в своей картинке: следов прошлой дуги не остаётся.
class Dial final : public Control
{
public:
    struct Look
    {
        float radius;                  // металл
        int teeth;                     // зубцов накатки
        int light;                     // профиль света
        float arc, tickFrom, tickTo;   // радиусы дуги (0 - нет) и шкалы
        float pointFrom, pointTo, pointWidth;
        int ticks, major;
        float half, grip;              // половина рисунка и радиус захвата
        bool gold;
    };
    static Look amount();
    static Look macro (int position);
    static Look trim (bool output);

    Dial (juce::RangedAudioParameter&, juce::String title, juce::String hint, const Look&, juce::Point<float> centre,
          const Artwork&);

    void paint (juce::Graphics&) override;
    bool hitTest (int x, int y) override;

private:
    void render (float scale, juce::Point<float> offset);

    Look look;
    juce::Point<float> centre;
    const Artwork& artwork;
    juce::SharedResourcePointer<Metal> metal;
    juce::Image image;
    std::array<float, 6> drawn {};
};

// Число под ручкой: его тоже можно тянуть
class Number final : public Control
{
public:
    Number (juce::RangedAudioParameter&, juce::String title, juce::String hint, float size, juce::Colour = colour::ink);
    void paint (juce::Graphics&) override;

private:
    float size;
    juce::Colour tint;
};

// Горизонтальный ползунок
class Fader final : public Control
{
public:
    Fader (juce::RangedAudioParameter&, juce::String title, juce::String hint);
    void paint (juce::Graphics&) override;
};

// Точка на кривой тона: та же ручка
class Node final : public Control
{
public:
    Node (juce::RangedAudioParameter&, juce::String title, juce::String hint);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void setHot (bool lit);

private:
    bool hot = false;
};

// Кнопки: слово, значок, переключатель или произвольный рисунок
class Button final : public juce::Button
{
public:
    using Paint = std::function<void (juce::Graphics&, juce::Rectangle<float>, bool on, bool over)>;
    Button (const juce::String& name, Paint);
    void paintButton (juce::Graphics&, bool over, bool down) override;

    static Paint word (juce::String text, float size);
    static Paint icon (Icon, float size);
    static Paint toggle();

private:
    Paint draw;
};

// Столбик уровня из 36 делений
class Meter final : public juce::Component, public juce::SettableTooltipClient
{
public:
    enum class Kind { level, reduction };
    explicit Meter (Kind);
    // db - пик за кадр или подавление; seconds - время кадра
    void update (float db, float seconds);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override; // сбросить лампу перегрузки

private:
    static constexpr int segments = 36;
    Kind kind;
    float shown = -100.0f, clip = 0.0f;
    int lit = 0;
};

} // namespace drumit::ui
