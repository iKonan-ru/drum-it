#include "Parameters.h"

namespace drumit
{

namespace
{
struct Macro
{
    const char* name;
    float start = 50.0f;
};

struct ModeInfo
{
    const char* name;
    std::vector<Macro> macros;
};

// в порядке drumit::Mode, начиная с Kick
const std::vector<ModeInfo>& modes()
{
    static const std::vector<ModeInfo> list {
        { "Kick", { { "Depth" }, { "Punch" }, { "Click" }, { "Tight" } } },
        { "Snare", { { "Body" }, { "Attack" }, { "Crack" }, { "Space" }, { "Sustain" } } },
        { "Hi-Hat", { { "Body" }, { "Softness" }, { "Wash" }, { "Air" } } },
        { "Toms", { { "Depth" }, { "Attack" }, { "Sustain" }, { "Tight" } } },
        { "Overheads", { { "Body" }, { "Smooth" }, { "Air" }, { "Width" } } },
        { "Room", { { "Crush" }, { "Size" }, { "Tone" }, { "Width" } } },
        { "Percussion", { { "Body" }, { "Attack" }, { "Tone" }, { "Space", 0.0f } } },
        { "Drum Bus", { { "Glue" }, { "Punch" }, { "Density" }, { "Color" } } },
    };
    return list;
}

// "Hi-Hat Softness" -> "hi_hat_softness"
juce::ParameterID makeId (const juce::String& name)
{
    return { name.toLowerCase().replaceCharacters (" -", "__"), 1 };
}

std::unique_ptr<juce::AudioParameterFloat> percent (const juce::String& name, float start)
{
    const auto text = [] (float value, int) {
        return juce::String (value, std::abs (value - std::round (value)) < 0.05f ? 0 : 1);
    };
    return std::make_unique<juce::AudioParameterFloat> (
        makeId (name), name, juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f), start,
        juce::AudioParameterFloatAttributes().withLabel ("%").withStringFromValueFunction (text));
}

std::unique_ptr<juce::AudioParameterFloat> level (const char* id, const juce::String& name)
{
    return std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { id, 1 }, name, juce::NormalisableRange<float> (-18.0f, 18.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB").withStringFromValueFunction (
            [] (float value, int) { return juce::String (value, 1); }));
}

std::unique_ptr<juce::AudioParameterFloat> number (const juce::String& name, float from, float to, float step, float start,
                                                   const char* unit, bool automatable = true)
{
    const int digits = step >= 1.0f ? 0 : step >= 0.1f ? 1 : 2;
    const bool volume = from <= LayerSettings::silentDb;
    return std::make_unique<juce::AudioParameterFloat> (
        makeId (name), name, juce::NormalisableRange<float> (from, to, step), start,
        juce::AudioParameterFloatAttributes()
            .withLabel (unit)
            .withAutomatable (automatable)
            .withStringFromValueFunction ([digits, volume] (float value, int) {
                return volume && value <= LayerSettings::silentDb ? juce::String ("-inf") : juce::String (value, digits);
            })
            .withValueFromStringFunction ([from] (const juce::String& text) {
                return text.trim().startsWithIgnoreCase ("-inf") ? from : text.getFloatValue();
            }));
}

std::unique_ptr<juce::AudioParameterChoice> choice (juce::ParameterID id, const juce::String& name,
                                                    const juce::StringArray& items, int start, bool automatable = true)
{
    return std::make_unique<juce::AudioParameterChoice> (
        id, name, items, start, juce::AudioParameterChoiceAttributes().withAutomatable (automatable));
}

// список, а не AudioParameterBool: тот отдаёт хосту присланное 0,86 вместо 1, и проект после загрузки отличается
std::unique_ptr<juce::AudioParameterChoice> toggle (juce::ParameterID id, const juce::String& name, bool on)
{
    return choice (id, name, { "Off", "On" }, on ? 1 : 0);
}
} // namespace

juce::StringArray modeNames()
{
    juce::StringArray names;
    for (const auto& mode : modes())
        names.add (mode.name);
    return names;
}

juce::StringArray macroNames (int mode)
{
    juce::StringArray names;
    for (const auto& macro : modes()[static_cast<size_t> (mode - 1)].macros)
        names.add (macro.name);
    return names;
}

juce::String modeId (int mode, const juce::String& part)
{
    return makeId (juce::String (modes()[static_cast<size_t> (mode - 1)].name) + " " + part).getParamID();
}

juce::String layerId (int mode, int slot, const juce::String& part)
{
    return modeId (mode, "Layer " + juce::String (slot + 1) + " " + part);
}

juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    juce::StringArray choices { "None" };
    choices.addArray (modeNames());

    layout.add (choice ({ id::mode, 1 }, "Mode", choices, 0, false),
                level (id::input, "Input"),
                level (id::output, "Output"),
                toggle ({ id::link, 1 }, "Link", false),
                toggle ({ id::autoGain, 1 }, "Auto Gain", true),
                choice ({ id::quality, 1 }, "Quality", { "Standard", "High Quality" }, 0, false),
                std::make_unique<juce::AudioParameterBool> (juce::ParameterID { id::bypass, 1 }, "Bypass", false));

    for (const auto& mode : modes())
    {
        const juce::String name (mode.name);
        const auto full = [&] (const char* part) { return name + " " + part; };
        auto group = std::make_unique<juce::AudioProcessorParameterGroup> (makeId (name).getParamID(), name, " ");

        group->addChild (percent (full ("Amount"), 50.0f));
        for (const auto& macro : mode.macros)
            group->addChild (percent (full (macro.name), macro.start));

        if (name == "Kick")
            group->addChild (choice (makeId (full ("Character")), full ("Character"), { "Modern", "Fat", "Heavy" }, 0),
                             toggle (makeId (full ("Adaptive EQ")), full ("Adaptive EQ"), true));
        else if (name == "Snare")
            group->addChild (choice (makeId (full ("Character")), full ("Character"), { "Tight", "Punch", "Big" }, 1));
        else if (name == "Toms")
            group->addChild (toggle (makeId (full ("Auto Balance")), full ("Auto Balance"), true));

        if (name == "Kick" || name == "Snare")
        {
            const LayerSettings start;
            group->addChild (number (full ("Layer"), -61.0f, 6.0f, 0.1f, start.levelDb, "dB"),
                             percent (full ("Layer Dynamics"), start.dynamics),
                             number (full ("Layer Threshold"), -50.0f, -3.0f, 0.1f, start.thresholdDb, "dB"),
                             number (full ("Layer Retrigger"), 20.0f, 100.0f, 1.0f, name == "Kick" ? 35.0f : 24.0f, "ms"));
            for (int slot = 1; slot <= LayerSettings::slots; ++slot)
            {
                const auto own = [&] (const char* part) { return name + " Layer " + juce::String (slot) + " " + part; };
                // высота пересчитывается вне звукового потока: автоматизация звучала бы не вовремя
                group->addChild (number (own ("Level"), -61.0f, 6.0f, 0.1f, 0.0f, "dB"),
                                 number (own ("Pitch"), -12.0f, 12.0f, 0.1f, 0.0f, "st", false),
                                 number (own ("Offset"), -1.0f, 15.0f, 0.01f, 0.0f, "ms"),
                                 toggle (makeId (own ("Invert")), own ("Invert"), false),
                                 toggle (makeId (own ("Mute")), own ("Mute"), false));
            }
        }

        layout.add (std::move (group));
    }

    return layout;
}

std::array<ModeValues, 9> modeValues (const juce::AudioProcessorValueTreeState& state)
{
    std::array<ModeValues, 9> result;

    for (size_t i = 0; i < modes().size(); ++i)
    {
        const auto& mode = modes()[i];
        const auto value = [&] (const juce::String& part) {
            return state.getRawParameterValue (makeId (juce::String (mode.name) + " " + part).getParamID());
        };

        auto& values = result[i + 1];
        values.amount = value ("Amount");
        for (size_t m = 0; m < mode.macros.size(); ++m)
            values.macros[m] = value (mode.macros[m].name);
        values.character = value ("Character");
        values.autoBalance = value ("Auto Balance");
        values.adaptiveEq = value ("Adaptive EQ");
        values.layer = value ("Layer");
        values.dynamics = value ("Layer Dynamics");
        values.threshold = value ("Layer Threshold");
        values.retrigger = value ("Layer Retrigger");
        for (size_t s = 0; s < values.slots.size(); ++s)
        {
            const auto own = [&] (const char* part) { return value ("Layer " + juce::String (s + 1) + " " + part); };
            values.slots[s] = { own ("Level"), own ("Pitch"), own ("Offset"), own ("Invert"), own ("Mute") };
        }
    }

    return result;
}

} // namespace drumit
