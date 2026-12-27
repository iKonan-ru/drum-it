#include "Theme.h"

#include <BinaryData.h>

namespace drumit::ui
{

juce::String ru (const char* text) { return juce::String::fromUTF8 (text); }

juce::Font font (float size, Weight weight, float spacing)
{
    using juce::Typeface;
    struct Faces
    {
        Typeface::Ptr light = Typeface::createSystemTypefaceFor (BinaryData::OpenSansLight_ttf, BinaryData::OpenSansLight_ttfSize);
        Typeface::Ptr regular = Typeface::createSystemTypefaceFor (BinaryData::OpenSansRegular_ttf, BinaryData::OpenSansRegular_ttfSize);
        Typeface::Ptr bold = Typeface::createSystemTypefaceFor (BinaryData::OpenSansSemiBold_ttf, BinaryData::OpenSansSemiBold_ttfSize);
    };
    static juce::SharedResourcePointer<Faces> faces;
    const auto& face = weight == Weight::light ? faces->light : weight == Weight::regular ? faces->regular : faces->bold;
    return juce::Font (juce::FontOptions (face).withPointHeight (size).withKerningFactor (spacing));
}

float pixelScale (juce::Graphics& g) { return g.getInternalContext().getPhysicalPixelScaleFactor(); }

Weight thin (juce::Graphics& g) { return pixelScale (g) < 1.4f ? Weight::regular : Weight::light; }

void drawText (juce::Graphics& g, const juce::String& text, float x, float y, float size, juce::Colour colour,
               juce::Justification place, float spacing)
{
    g.setColour (colour);
    g.setFont (font (size, thin (g), spacing));
    constexpr float reach = 400.0f;
    const float left = place.testFlags (juce::Justification::left)    ? x
                       : place.testFlags (juce::Justification::right) ? x - reach
                                                                       : x - reach * 0.5f;
    g.drawText (text, juce::Rectangle<float> (left, y - 17.0f, reach, 24.0f), place, false);
}

juce::String withMinus (const juce::String& number)
{
    return number.replaceCharacter ('-', static_cast<juce::juce_wchar> (0x2212));
}

namespace
{
struct Drawing
{
    juce::Path path;
    float view;
};

const Drawing& drawing (Icon icon)
{
    static const auto all = [] {
        std::vector<Drawing> list;
        const auto add = [&] (float view, const char* data) { list.push_back ({ juce::Drawable::parseSVGPath (data), view }); };
        // режимы, в порядке drumit::Mode
        add (48, "M4 22A17 17 0 0 1 21 5H28M4 22A17 17 0 0 0 21 39H28M44 22A16 17 0 1 1 12 22A16 17 0 1 1 44 22M36 28A"
                 "3.5 3.5 0 1 1 29 28A3.5 3.5 0 1 1 36 28M8 33L5 43M39 34L43 43M16 36L14 43M12 10H17M4 22H14M20 5V8M36"
                 " 6L35 9M46 22H42");
        add (48, "M4 15A20 7 0 1 0 44 15A20 7 0 1 0 4 15M4 15V33A20 7 0 0 0 44 33V15M4 29A20 7 0 0 0 44 29M10 21V36M24"
                 " 24V39M38 21V36M9 23L24 36L39 23");
        add (48, "M23 3V11M20 5H27M3 19Q5 16 20 12Q23 9 28 12Q43 16 45 19H3ZM4 23Q24 31 44 23ZM24 27V44M14 44L24 35L34"
                 " 44");
        add (48, "M3 12Q11 5 20 12L21 25Q13 31 4 26ZM3 12Q11 16 20 12M25 19Q34 13 44 19V37Q35 41 25 37ZM25 19Q34 24 44"
                 " 19M27 38L26 44M42 38L43 44M11 29V36L6 41M11 36L17 41M34 22V39");
        add (48, "M6 6Q10 2 13 5L23 17L16 23L5 11Q3 8 6 6ZM11 17L18 11M42 6Q38 2 35 5L25 17L32 23L43 11Q45 8 42 6ZM37 "
                 "17L30 11M5 38A21 6 0 0 1 43 38ZM24 39V46M24 26V31");
        add (48, "M24 3L44 14V34L24 45L4 34V14ZM4 14L24 25L44 14M24 25V45M10 25V29M15 24V32M34 26V30M39 23V27");
        add (48, "M10 10A14 5 0 1 1 38 10A14 5 0 1 1 10 10M10 10Q9 23 17 42Q24 46 31 42Q39 23 38 10M12 18Q24 24 36 18M"
                 "18 15V24M30 15V24M17 39Q24 42 31 39");
        add (48, "M8 5V15M8 23V43M20 5V29M20 37V43M32 5V12M32 20V43M42 5V25M42 33V43M5 15H11V23H5ZM17 29H23V37H17ZM29 "
                 "12H35V20H29ZM39 25H45V33H39Z");
        add (24, "M10 14L14 10M8 11L5 14A4 4 0 1 0 10 19L13 16M16 13L19 10A4 4 0 1 0 14 5L11 8");
        add (24, "M12 2V11M6 4.8A9.2 9.2 0 1 0 18 4.8");
        add (24, "M4 8L12 16L20 8");
        add (24, "M2 12C5 12 5 5 8 5S11 19 14 19S17 9 19 9S21 12 22 12");
        add (24, "M4 16L12 8L20 16");
        add (24, "M6 4L20 12L6 20Z");
        add (24, "M5 3V21M2 12H8L10 6L13 18L15 9L17 14L19 12H22");
        add (24, "M19.5 12A7.5 7.5 0 1 1 4.5 12A7.5 7.5 0 1 1 19.5 12M4 21L20 3");
        add (24, "M4 18V6L12 15L20 6V18");
        add (24, "M18 7Q16 5 12 5Q6 5 6 8.5Q6 12 12 12Q18 12 18 15.5Q18 19 12 19Q8 19 6 17");
        add (24, "M3 6H21M9 6V3H15V6M5 6L6.5 21H17.5L19 6M10 10V17M14 10V17");
        add (24, "M12 4V20M4 12H20");
        add (24, "M9 5L4 10L9 15M4 10H14.5A5 5 0 0 1 14.5 20H9");
        add (24, "M15 4L7 12L15 20");
        add (24, "M9 4L17 12L9 20");
        add (24, "M3 3H17L21 7V21H3ZM7 3V10H16V3M7 21V14H17V21");
        add (24, "M4 20L5 15L16 4L20 8L9 19ZM13 7L17 11");
        return list;
    }();
    return all[static_cast<size_t> (icon)];
}
} // namespace

void drawIcon (juce::Graphics& g, Icon icon, juce::Rectangle<float> area, juce::Colour colour)
{
    const auto& [path, view] = drawing (icon);
    const float scale = area.getWidth() / view;
    g.setColour (colour);
    g.strokePath (path, juce::PathStrokeType (1.55f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded),
                  juce::AffineTransform::scale (scale).translated (area.getPosition()));
}

void drawLogo (juce::Graphics& g, juce::Point<float> at)
{
    static const auto name = [] {
        auto path = juce::Drawable::parseSVGPath (
        "M0 10H26Q40 10 40 22.5T26 35H0ZM3.8 13.6V31.4H26Q36 31.4 36 22.5T26 13.6ZM44 35V24Q44 16 53 16H61Q69"
        " 16 69 23H65.4Q65.4 19.5 60.5 19.5H53Q47.6 19.5 47.6 24V35ZM73 16H76.7V26Q76.7 31.6 83 31.6H94Q100.3"
        " 31.6 100.3 26V16H104V26Q104 35 94 35H83Q73 35 73 26ZM109 35V24Q109 16 118 16H124Q129 16 131 19Q133 "
        "16 138 16H144Q153 16 153 24V35H149.4V24Q149.4 19.4 144 19.4H138Q132.8 19.4 132.8 24V35H129.2V24Q129."
        "2 19.4 124 19.4H118Q112.6 19.4 112.6 24V35ZM179 10H183V35H179ZM188 10H220V13.6H206V35H202V13.6H188Z");
        path.setUsingNonZeroWinding (false);
        return path;
    }();
    static const auto stick = juce::Drawable::parseSVGPath (
        "M152.1 42.6L169.4 5.3C168.3 3.8 169.8 .2 172.3 .2C176 .2 176.1 4.8 172.2 6.5L156 44.2C154.8 46.5 151"
        " 45.1 152.1 42.6Z");
    const auto place = juce::AffineTransform::translation (2.0f, 2.0f).scaled (148.0f / 224.0f).translated (at);
    g.setColour (juce::Colour (0xfff9efdf));
    g.fillPath (name, place);
    g.setColour (juce::Colour (0xfff6c664));
    g.fillPath (stick, place);
}

// ---------------------------------------------------------------------------------------------

namespace
{
constexpr float tipWidth = 280.0f, tipSize = 14.0f;

juce::TextLayout tipLayout (const juce::String& text)
{
    juce::AttributedString all;
    all.setLineSpacing (3.0f);
    all.append (text.upToFirstOccurrenceOf ("\n", true, false), font (tipSize, Weight::bold), colour::gold);
    all.append (text.fromFirstOccurrenceOf ("\n", false, false), font (tipSize, Weight::regular), colour::ink);
    juce::TextLayout layout;
    layout.createLayout (all, tipWidth - 24.0f);
    return layout;
}
} // namespace

juce::Rectangle<int> LookAndFeel::getTooltipBounds (const juce::String& text, juce::Point<int> at, juce::Rectangle<int> parent)
{
    const auto layout = tipLayout (text);
    const int width = juce::roundToInt (std::ceil (layout.getWidth())) + 26, height = juce::roundToInt (layout.getHeight()) + 20;
    return juce::Rectangle<int> (at.x - width / 2, at.y + 22, width, height).constrainedWithin (parent.reduced (8));
}

void LookAndFeel::drawTooltip (juce::Graphics& g, const juce::String& text, int width, int height)
{
    const auto area = juce::Rectangle<int> (width, height).toFloat();
    g.setColour (juce::Colour (0xff0d0b0a));
    g.fillRoundedRectangle (area, 6.0f);
    g.setColour (juce::Colour (0xff57493b));
    g.drawRoundedRectangle (area.reduced (0.5f), 6.0f, 1.0f);
    tipLayout (text).draw (g, area.reduced (12.0f, 9.0f));
}

void LookAndFeel::drawCornerResizer (juce::Graphics& g, int w, int h, bool over, bool dragging)
{
    g.setColour (over || dragging ? colour::gold : colour::dim);
    for (float d = 4.0f; d < 13.0f; d += 4.0f)
        g.drawLine (static_cast<float> (w) - 4.0f - d, static_cast<float> (h) - 4.0f, static_cast<float> (w) - 4.0f,
                    static_cast<float> (h) - 4.0f - d, 1.0f);
}

} // namespace drumit::ui
