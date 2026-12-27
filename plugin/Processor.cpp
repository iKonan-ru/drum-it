#include "Processor.h"

#include "ui/Editor.h"

namespace drumit
{

namespace
{
constexpr auto formatProperty = "format";
constexpr int formatVersion = 2; // 1 - XML без сэмплов
constexpr auto autoGainProperty = "auto_gain_db";
constexpr auto kickToneProperty = "kick_tone_hz";
constexpr auto hitLevelProperty = "hit_level_db";
constexpr std::array<const char*, SnareRing::most> ringProperties { "snare_ring_1_hz", "snare_ring_2_hz" };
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
      values (modeValues (state)),
      samples (core, values, [this] { triggerAsyncUpdate(); }),
      presets (state, samples, [this] (int loaded) { resetSolo (loaded); })
{
    listen (true);
}

Processor::~Processor()
{
    listen (false);
    cancelPendingUpdate();
}

// режим меняет задержку, высота сэмпла - сам звук
void Processor::listen (bool on)
{
    juce::StringArray names { id::mode };
    for (const int layerMode : { 1, 2 })
        for (int slot = 0; slot < LayerSettings::slots; ++slot)
            names.add (layerId (layerMode, slot, "Pitch"));
    for (const auto& name : names)
        on ? state.addParameterListener (name, this) : state.removeParameterListener (name, this);
}

void Processor::resetSolo (int layerMode)
{
    if (hasLayers (layerMode))
        for (int slot = 0; slot < LayerSettings::slots; ++slot)
            solo (layerMode, slot).store (false);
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
    samples.prepare (sampleRate);
    handleAsyncUpdate();
}

Settings Processor::settings() const
{
    const int index = juce::roundToInt (mode.load());
    Settings now;
    now.mode = static_cast<Mode> (index);
    now.inputDb = input.load();
    now.outputDb = output.load();
    now.bypass = bypass.load() >= 0.5f;
    now.autoGain = autoGain.load() >= 0.5f;
    now.highQuality = quality.load() >= 0.5f;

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

    if (own.layer != nullptr)
    {
        now.layers.levelDb = own.layer->load();
        now.layers.dynamics = own.dynamics->load();
        now.layers.thresholdDb = own.threshold->load();
        now.layers.retriggerMs = own.retrigger->load();
        for (size_t i = 0; i < own.slots.size(); ++i)
        {
            const auto& slot = own.slots[i];
            now.layers.slot[i] = { slot.level->load(), slot.offset->load(), slot.invert->load() >= 0.5f,
                                   slot.mute->load() >= 0.5f, solos[static_cast<size_t> (index - 1)][i].load() };
        }
    }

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
    samples.render();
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
    const auto rings = core.snareRings();
    for (size_t i = 0; i < rings.size(); ++i)
        tree.setProperty (ringProperties[i], rings[i], nullptr);
    presets.store (tree);
    tree.appendChild (samples.save(), nullptr);

    juce::MemoryOutputStream stream (data, false);
    tree.writeToStream (stream);
}

void Processor::setStateInformation (const void* data, int size)
{
    juce::ValueTree tree;
    if (const auto xml = getXmlFromBinary (data, size))
        tree = juce::ValueTree::fromXml (*xml);
    else if (const auto type = state.state.getType().toString().toStdString();
             static_cast<size_t> (size) > type.size() && std::memcmp (data, type.c_str(), type.size() + 1) == 0)
        tree = juce::ValueTree::readFromData (data, static_cast<size_t> (size));

    if (! tree.hasType (state.state.getType()))
        return;

    const auto sounds = tree.getChildWithName (Samples::treeType);
    tree.removeChild (sounds, nullptr);
    state.replaceState (tree);
    for (const int layerMode : { 1, 2 })
        resetSolo (layerMode);
    presets.recall (tree);
    samples.restore (sounds);
    core.restoreAutoGain (static_cast<float> (tree.getProperty (autoGainProperty, 0.0f)));
    core.restoreKickTone (static_cast<float> (tree.getProperty (kickToneProperty, 0.0f)));
    core.restoreHitLevel (static_cast<float> (tree.getProperty (hitLevelProperty, 0.0f)));
    std::array<float, SnareRing::most> rings {};
    for (size_t i = 0; i < rings.size(); ++i)
        rings[i] = static_cast<float> (tree.getProperty (ringProperties[i], 0.0f));
    core.restoreSnareRings (rings);
}

} // namespace drumit

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new drumit::Processor();
}
