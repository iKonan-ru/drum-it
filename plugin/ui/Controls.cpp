#include "Controls.h"

#include "Settings.h"

namespace drumit::ui
{

Control::Control (juce::RangedAudioParameter& p, juce::String t, juce::String h)
    : juce::Slider (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox),
      parameter (p), heading (std::move (t)), about (std::move (h))
{
    setMouseDragSensitivity (200);
    // Shift - точная настройка
    setVelocityModeParameters (0.4, 1, 0.0, true, juce::ModifierKeys::shiftModifier);
    // пробел и стрелки остаются у DAW
    setWantsKeyboardFocus (false);
    setMouseClickGrabsKeyboardFocus (false);
    setTitle (heading);
    attachment = std::make_unique<juce::SliderParameterAttachment> (parameter, *this);
    last = getValue();
}

juce::String Control::valueText()
{
    const auto unit = parameter.getLabel();
    if (parameter.getNormalisableRange().start <= LayerSettings::silentDb && getValue() <= static_cast<double> (LayerSettings::silentDb))
        return withMinus ("-") + juce::String::charToString (0x221e) + " " + unit;
    const float step = parameter.getNormalisableRange().interval;
    const int digits = unit == "%" || step >= 1.0f ? 0 : step >= 0.1f ? 1 : 2;
    const auto number = digits == 0 ? juce::String (juce::roundToInt (getValue())) : juce::String (getValue(), digits);
    return withMinus (number.containsAnyOf ("123456789") ? number : number.removeCharacters ("-")) + (unit == "%" ? "" : " ") + unit;
}

juce::String Control::getTooltip()
{
    if (isMouseButtonDown())
        return {};
    return heading + ": " + valueText() + "\n" + about + (effect ? effect() : juce::String());
}

void Control::mouseEnter (const juce::MouseEvent& e)
{
    juce::Slider::mouseEnter (e);
    over = true;
    if (onHover)
        onHover (true);
    repaint();
}

void Control::mouseExit (const juce::MouseEvent& e)
{
    juce::Slider::mouseExit (e);
    over = false;
    if (onHover)
        onHover (false);
    repaint();
}

void Control::mouseDown (const juce::MouseEvent& e)
{
    const juce::ScopedValueSetter<bool> user (byUser, true);
    juce::Slider::mouseDown (e);
}

void Control::mouseDrag (const juce::MouseEvent& e)
{
    const juce::ScopedValueSetter<bool> user (byUser, true);
    juce::Slider::mouseDrag (e);
}

void Control::mouseDoubleClick (const juce::MouseEvent& e)
{
    const juce::ScopedValueSetter<bool> user (byUser, true);
    juce::Slider::mouseDoubleClick (e);
}

void Control::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    const juce::ScopedValueSetter<bool> user (byUser, true);
    juce::Slider::mouseWheelMove (e, wheel);
}

void Control::valueChanged()
{
    const double before = std::exchange (last, getValue());
    if (byUser && onUserChange && ! juce::exactlyEqual (before, last))
        onUserChange (before, last);
}

// ---------------------------------------------------------------------------------------------

namespace
{
constexpr float turnFrom = -0.75f * juce::MathConstants<float>::pi, turnRange = 1.5f * juce::MathConstants<float>::pi;
} // namespace

Dial::Look Dial::amount() { return { 100, 150, 0, 109, 115, 123, 54, 96, 3.8f, 40, 4, 136, 112, true }; }
Dial::Look Dial::macro (int position) { return { 52, 110, 1 + position, 57.5f, 62, 67.5f, 27, 47, 2.4f, 30, 3, 76, 60, false }; }
Dial::Look Dial::trim (bool output) { return { 23.5f, 64, output ? 6 : 5, 0, 29, 33, 9, 21.5f, 1.8f, 12, 2, 40, 32, false }; }

Dial::Dial (juce::RangedAudioParameter& p, juce::String title, juce::String hint, const Look& l, juce::Point<float> c,
            const Artwork& a)
    : Control (p, std::move (title), std::move (hint)), look (l), centre (c), artwork (a)
{
    setBounds (juce::Rectangle<float> (look.half * 2.0f, look.half * 2.0f).withCentre (centre).toNearestInt());
}

bool Dial::hitTest (int x, int y)
{
    return juce::Point<int> (x, y).toFloat().getDistanceFrom (getLocalBounds().toFloat().getCentre()) <= look.grip;
}

void Dial::paint (juce::Graphics& g)
{
    const float scale = pixelScale (g);
    // картинка ложится ровно на пиксели экрана и при дробном масштабе
    const auto corner = getPosition().toFloat() * scale;
    const juce::Point<float> whole (std::floor (corner.x), std::floor (corner.y)), offset = corner - whole;

    const std::array<float, 6> wanted { scale, offset.x, offset.y, static_cast<float> (valueToProportionOfLength (getValue())),
                                        isEnabled() ? 1.0f : 0.0f, artwork.scale() };
    if (wanted != drawn)
    {
        drawn = wanted;
        render (scale, offset);
    }
    g.drawImageTransformed (image, juce::AffineTransform::translation (-offset).scaled (1.0f / scale));
}

void Dial::render (float scale, juce::Point<float> offset)
{
    const int size = static_cast<int> (std::ceil (look.half * 2.0f * scale)) + 1;
    image = juce::Image (juce::Image::ARGB, size, size, true, juce::SoftwareImageType());

    const float value = static_cast<float> (valueToProportionOfLength (getValue())), turn = turnFrom + turnRange * value;
    const auto middle = offset + juce::Point<float> (look.half, look.half) * scale;
    {
        juce::Graphics g (image);
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);

        // накатка берётся из снимка корпуса; рисунок повторяется через зубец
        juce::Path ring;
        ring.addCentredArc (middle.x, middle.y, look.radius * 1.002f * scale, look.radius * 1.002f * scale, 0, 0,
                            juce::MathConstants<float>::twoPi, true);
        ring.addCentredArc (middle.x, middle.y, look.radius * 0.951f * scale, look.radius * 0.951f * scale, 0, 0,
                            juce::MathConstants<float>::twoPi, true);
        ring.setUsingNonZeroWinding (false);
        const float tooth = juce::MathConstants<float>::twoPi / static_cast<float> (look.teeth);
        const auto source = centre * artwork.scale();
        {
            const juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (ring);
            g.drawImageTransformed (artwork.body, juce::AffineTransform::translation (-source)
                                                      .rotated (turn - tooth * std::floor (turn / tooth))
                                                      .scaled (scale / artwork.scale())
                                                      .translated (middle));
        }
    }
    metal->draw (image, middle, look.radius * 0.9285f * scale, scale, look.light, turn);

    juce::Graphics g (image);
    g.addTransform (juce::AffineTransform::scale (scale).translated (middle));
    const float alpha = isEnabled() ? 1.0f : 0.35f;

    for (int i = 0; i <= look.ticks; ++i)
    {
        const bool major = i % look.major == 0;
        const float angle = turnFrom + turnRange * static_cast<float> (i) / static_cast<float> (look.ticks);
        const float length = look.tickTo - look.tickFrom, from = look.tickFrom + (major ? 0.0f : length * 0.25f),
                    to = look.tickTo - (major ? 0.0f : length * 0.15f);
        g.setColour (colour::ink.withAlpha ((major ? 0.95f : 0.6f) * alpha));
        g.drawLine (from * std::sin (angle), -from * std::cos (angle), to * std::sin (angle), -to * std::cos (angle),
                    major ? 1.5f : 1.0f);
    }

    if (look.arc > 0.0f && value > 0.002f)
    {
        juce::Path arc;
        arc.addCentredArc (0, 0, look.arc, look.arc, 0, turnFrom, turn, true);
        const auto stroke = [&] (float width, juce::Colour colour) {
            g.setColour (colour.withMultipliedAlpha (alpha));
            g.strokePath (arc, { width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded });
        };
        stroke (13.0f, colour::glow.withAlpha (0.043f));
        stroke (9.5f, colour::glow.withAlpha (0.078f));
        stroke (6.5f, colour::glow.withAlpha (0.15f));
        stroke (4.0f, colour::glow.withAlpha (0.25f));
        stroke (1.8f, juce::Colour (0xffffe5ad));
    }

    // метка
    g.addTransform (juce::AffineTransform::rotation (turn));
    const auto line = [&] (juce::Colour colour, float width, float x) {
        juce::Path path;
        path.startNewSubPath (x, -look.pointFrom);
        path.lineTo (x, -look.pointTo);
        g.setColour (colour.withMultipliedAlpha (alpha));
        g.strokePath (path, { width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded });
    };
    line (look.gold ? juce::Colour (0x66fff4e4) : juce::Colour (0x800a0807), look.pointWidth + 1.2f, look.gold ? 0.7f : 0.5f);
    line (look.gold ? juce::Colour (0xff241b14) : juce::Colour (0xfffff2dc), look.pointWidth, 0.0f);
}

// ---------------------------------------------------------------------------------------------

Number::Number (juce::RangedAudioParameter& p, juce::String title, juce::String hint, float s, juce::Colour t)
    : Control (p, std::move (title), std::move (hint)), size (s), tint (t)
{
    setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
}

void Number::paint (juce::Graphics& g)
{
    g.setColour (over && isEnabled() ? (tint == colour::gold ? juce::Colours::white : colour::gold)
                                      : tint.withMultipliedAlpha (isEnabled() ? 1.0f : 0.5f));
    g.setFont (font (size, thin (g)));
    g.drawText (valueText(), getLocalBounds().toFloat(), juce::Justification::centred, false);
}

Fader::Fader (juce::RangedAudioParameter& p, juce::String title, juce::String hint)
    : Control (p, std::move (title), std::move (hint))
{
    setSliderStyle (juce::Slider::LinearBar);
    setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
    setSliderSnapsToMousePosition (true);
}

void Fader::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    const auto rail = area.withTrimmedTop (13.0f).withHeight (4.0f);
    const float at = rail.getWidth() * static_cast<float> (valueToProportionOfLength (getValue()));
    g.setColour (juce::Colour (0x14ffffff));
    g.fillRoundedRectangle (rail.translated (0.0f, 1.0f), 2.0f);
    g.setColour (juce::Colour (0xff110e0c));
    g.fillRoundedRectangle (rail, 2.0f);
    g.setColour (colour::gold);
    g.fillRoundedRectangle (rail.withWidth (at), 2.0f);

    const juce::Rectangle<float> cap (juce::jlimit (0.0f, rail.getWidth() - 10.0f, at - 5.0f), 3.0f, 10.0f, 24.0f);
    g.setColour (juce::Colour (0x66000000));
    g.fillRoundedRectangle (cap.translated (0.0f, 2.0f).expanded (1.0f), 3.0f);
    juce::ColourGradient metal (juce::Colour (0xff8d7458), cap.getX(), 0, juce::Colour (0xff7e674e), cap.getRight(), 0, false);
    metal.addColour (0.28, juce::Colour (0xfff6ddbd));
    metal.addColour (0.42, juce::Colour (0xfffff0d8));
    metal.addColour (0.70, juce::Colour (0xffc8a884));
    g.setGradientFill (metal);
    g.fillRoundedRectangle (cap, 2.5f);
    g.setColour (juce::Colour (0xff4a3a2a));
    g.fillRect (cap.getX() + 4.5f, 7.0f, 1.0f, 16.0f);
}

Node::Node (juce::RangedAudioParameter& p, juce::String title, juce::String hint)
    : Control (p, std::move (title), std::move (hint))
{
    setSize (26, 26);
    setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
}

// точка едет вслед за ручкой, поэтому перемещение считается от панели, а не от самой точки
void Node::mouseDown (const juce::MouseEvent& e) { Control::mouseDown (e.getEventRelativeTo (getParentComponent())); }
void Node::mouseDrag (const juce::MouseEvent& e) { Control::mouseDrag (e.getEventRelativeTo (getParentComponent())); }

void Node::setHot (bool lit)
{
    if (std::exchange (hot, lit) != lit)
        repaint();
}

void Node::paint (juce::Graphics& g)
{
    const auto dot = getLocalBounds().toFloat().withSizeKeepingCentre (10.0f, 10.0f);
    if (hot)
    {
        g.setColour (colour::glow.withAlpha (0.18f));
        g.fillEllipse (dot.expanded (5.0f));
        g.fillEllipse (dot.expanded (3.0f));
    }
    g.setColour (hot ? colour::gold : juce::Colour (0xff1d1917));
    g.fillEllipse (dot);
    g.setColour (juce::Colour (0xffffe5ad));
    g.drawEllipse (dot.reduced (0.8f), 1.6f);
}

// ---------------------------------------------------------------------------------------------

Button::Button (const juce::String& name, Paint p) : juce::Button (name), draw (std::move (p))
{
    setWantsKeyboardFocus (false);
    setMouseClickGrabsKeyboardFocus (false);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void Button::paintButton (juce::Graphics& g, bool over, bool)
{
    draw (g, getLocalBounds().toFloat(), getToggleState(), over);
}

namespace
{
juce::Colour buttonColour (bool on, bool over) { return on ? colour::gold : over ? juce::Colours::white : colour::ink; }
} // namespace

Button::Paint Button::word (juce::String text, float size)
{
    return [text, size] (juce::Graphics& g, juce::Rectangle<float> area, bool on, bool over) {
        g.setColour (buttonColour (on, over));
        g.setFont (font (size, thin (g)));
        g.drawText (text, area, juce::Justification::centred, false);
    };
}

Button::Paint Button::icon (Icon which, float size)
{
    return [which, size] (juce::Graphics& g, juce::Rectangle<float> area, bool on, bool over) {
        drawIcon (g, which, area.withSizeKeepingCentre (size, size), buttonColour (on, over));
    };
}

Button::Paint Button::toggle()
{
    return [] (juce::Graphics& g, juce::Rectangle<float> all, bool on, bool) {
        const auto area = all.withSizeKeepingCentre (43.0f, 21.0f);
        const auto edge = on ? colour::gold : juce::Colour (0xff8b8076);
        g.setColour (juce::Colour (on ? 0xff5a3c1d : 0xff171412));
        g.fillRoundedRectangle (area, 10.5f);
        g.setColour (edge);
        g.drawRoundedRectangle (area.reduced (0.7f), 9.8f, 1.4f);
        const auto dot = juce::Rectangle<float> (13.0f, 13.0f).withCentre ({ on ? area.getRight() - 11.0f : area.getX() + 11.0f, area.getCentreY() });
        if (on)
        {
            g.setColour (colour::glow.withAlpha (0.2f));
            g.fillEllipse (dot.expanded (2.5f));
        }
        g.setColour (edge);
        g.fillEllipse (dot);
    };
}

// ---------------------------------------------------------------------------------------------

Meter::Meter (Kind k) : kind (k) {}

void Meter::update (float db, float seconds)
{
    // пик виден сразу, спад 24 дБ в секунду
    shown = kind == Kind::level ? juce::jmax (db, shown - 24.0f * seconds) : db + (shown - db) * std::exp (-seconds / 0.06f);
    const float parts = kind == Kind::level ? (shown + 54.0f) / 1.5f : shown * 2.0f;
    const int count = juce::jlimit (0, segments, juce::roundToInt (parts));

    const bool lamp = clip > 0.0f;
    clip = kind == Kind::level && db >= 0.0f ? 2.0f : juce::jmax (0.0f, clip - seconds);
    if (std::exchange (lit, count) != count || lamp != (clip > 0.0f))
        repaint();
}

void Meter::mouseDown (const juce::MouseEvent&)
{
    clip = 0.0f;
    repaint();
}

void Meter::paint (juce::Graphics& g)
{
    // сверху 11 точек занимает лампа перегрузки
    const auto area = getLocalBounds().toFloat().reduced (3.0f, 0.0f).withTrimmedTop (11.0f);
    const bool level = kind == Kind::level;
    const auto line = [&] (int i) {
        const float y = level ? area.getBottom() - 2.0f - 8.0f * static_cast<float> (i) : area.getY() + 8.0f * static_cast<float> (i);
        return juce::Rectangle<float> (area.getX(), y, area.getWidth(), 2.0f);
    };
    if (level && lit > 0)
        for (const float spread : { 3.0f, 2.0f, 1.0f }) // мягкое свечение
        {
            g.setColour (colour::glow.withAlpha (0.06f));
            g.fillRoundedRectangle (line (lit - 1).getUnion (line (0)).expanded (spread), 1.0f + spread);
        }
    for (int i = 0; i < segments; ++i)
    {
        const bool on = i < lit;
        g.setColour (on ? (level ? juce::Colour (0xffffe0a6) : juce::Colour (0xfff0a35c))
                        : juce::Colour (level ? 0xff69605b : 0xff4b4440));
        g.fillRect (line (i));
    }
    if (level)
    {
        const juce::Rectangle<float> lamp (area.getX(), 0.0f, area.getWidth(), 4.0f);
        if (clip > 0.0f)
        {
            g.setColour (juce::Colour (0x44ff755d));
            g.fillRoundedRectangle (lamp.expanded (3.0f, 2.0f), 2.0f);
        }
        g.setColour (juce::Colour (clip > 0.0f ? 0xffff755d : 0xff57302a));
        g.fillRoundedRectangle (lamp, 1.0f);
    }
}

} // namespace drumit::ui
