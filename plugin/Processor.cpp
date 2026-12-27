#include "Processor.h"

#include "ui/Editor.h"

namespace drumit
{

namespace
{
constexpr auto formatProperty = "format";
constexpr int formatVersion = 1;
constexpr auto autoGainProperty = "auto_gain_db";
constexpr auto kickToneProperty = "kick_tone_hz";
constexpr auto hitLevelProperty = "hit_level_db";
} // namespace

Processor::Processor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo())
                          .withOutput ("Output", juce::AudioChannelSet::stereo())),
      state (*this, nullptr, "DrumIT", createLayout()),
      mode (*state.getRawParameterValue (id::mode)),
      input (*state.getRawParameterValue (id::input)),
      output (*state.getRawParameterValue (id::output)),
      bypass (*state.getRawParameterValue (id::bypass)),
      autoGain (*state.getRawParameterValue (id::autoGain)),
      quality (*state.getRawParameterValue (id::quality)),
      values (modeValues (state))
{
    state.addParameterListener (id::mode, this);
}

Processor::~Processor()
{
    state.removeParameterListener (id::mode, this);
    cancelPendingUpdate();
}

bool Processor::isBusesLayoutSupported (const BusesLayout& layout) const
{
    const auto in = layout.getMainInputChannelSet();
    return in == layout.getMainOutputChannelSet()
           && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
}

void Processor::prepareToPlay (double sampleRate, int)
{
    core.prepare (sampleRate);
    handleAsyncUpdate();
}

Settings Processor::settings() const
{
    const int index = juce::roundToInt (mode.load());
    Settings now { static_cast<Mode> (index), input.load(), output.load(), bypass.load() >= 0.5f,
                   autoGain.load() >= 0.5f, quality.load() >= 0.5f };

    const auto& own = values[static_cast<size_t> (index)];
    if (own.amount != nullptr)
        now.amount = own.amount->load();
    for (size_t i = 0; i < own.macros.size(); ++i)
        if (own.macros[i] != nullptr)
            now.macros[i] = own.macros[i]->load();
    if (own.character != nullptr)
        now.character = juce::roundToInt (own.character->load());
    if (own.autoBalance != nullptr)
        now.autoBalance = own.autoBalance->load() >= 0.5f;
    if (own.adaptiveEq != nullptr)
        now.adaptiveEq = own.adaptiveEq->load() >= 0.5f;

    return now;
}

void Processor::processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    const juce::ScopedNoDenormals noDenormals;
    const auto now = settings();
    monitor.before (audio, juce::Decibels::decibelsToGain (now.inputDb));
    core.process (audio.getArrayOfWritePointers(), audio.getNumChannels(), audio.getNumSamples(), now);
    monitor.after (audio);
}

juce::AudioProcessorParameter* Processor::getBypassParameter() const
{
    return state.getParameter (id::bypass);
}

// у каждого режима своя задержка; сообщать о ней DAW можно только из потока интерфейса
void Processor::parameterChanged (const juce::String&, float)
{
    if (juce::MessageManager::existsAndIsCurrentThread())
        handleAsyncUpdate();
    else
        triggerAsyncUpdate();
}

void Processor::handleAsyncUpdate()
{
    setLatencySamples (Engine::latency (settings().mode, getSampleRate()));
}

juce::AudioProcessorEditor* Processor::createEditor()
{
    return new ui::Editor (*this);
}

void Processor::getStateInformation (juce::MemoryBlock& data)
{
    auto tree = state.copyState();
    tree.setProperty (formatProperty, formatVersion, nullptr);
    // найденные громкость, тон бочки и уровень ударов: проект после открытия звучит так же, а не подстраивается заново
    tree.setProperty (autoGainProperty, core.autoGainDb(), nullptr);
    tree.setProperty (kickToneProperty, core.kickToneHz(), nullptr);
    tree.setProperty (hitLevelProperty, core.hitLevelDb(), nullptr);

    if (const auto xml = tree.createXml())
        copyXmlToBinary (*xml, data);
}

void Processor::setStateInformation (const void* data, int size)
{
    const auto xml = getXmlFromBinary (data, size);

    if (xml == nullptr || ! xml->hasTagName (state.state.getType()))
        return;

    const auto tree = juce::ValueTree::fromXml (*xml);
    state.replaceState (tree);
    core.restoreAutoGain (static_cast<float> (tree.getProperty (autoGainProperty, 0.0f)));
    core.restoreKickTone (static_cast<float> (tree.getProperty (kickToneProperty, 0.0f)));
    core.restoreHitLevel (static_cast<float> (tree.getProperty (hitLevelProperty, 0.0f)));
}

} // namespace drumit

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new drumit::Processor();
}
