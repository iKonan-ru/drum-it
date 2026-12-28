#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "Engine.h"
#include "Monitor.h"
#include "Parameters.h"
#include "Presets.h"
#include "Updates.h"

namespace drumit
{

class Processor final : public juce::AudioProcessor,
                        private juce::AudioProcessorValueTreeState::Listener,
                        private juce::AsyncUpdater
{
public:
    Processor();
    ~Processor() override;

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return samples.longest(); }

    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void prepareToPlay (double sampleRate, int maximumBlock) override;
    void releaseResources() override {}
    void reset() override { core.reset(); }
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorParameter* getBypassParameter() const override;

    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // для окна
    juce::AudioProcessorValueTreeState& parameters() { return state; }
    const Engine& engine() const { return core; }
    HitTrace& hits() { return core.hitTrace; }
    Settings settings() const;
    Monitor monitor;
    // Solo живёт до закрытия проекта; номер режима - 1 или 2
    std::atomic<bool>& solo (int layerMode, int slot) { return solos[static_cast<size_t> (layerMode - 1)][static_cast<size_t> (slot)]; }

private:
    void listen (bool on);
    void resetSolo (int layerMode);
    void parameterChanged (const juce::String&, float) override;
    void handleAsyncUpdate() override;

    juce::AudioProcessorValueTreeState state;
    std::atomic<float>& mode;
    std::atomic<float>& input;
    std::atomic<float>& output;
    std::atomic<float>& bypass;
    std::atomic<float>& autoGain;
    std::atomic<float>& quality;
    std::array<ModeValues, 6> values;
    Engine core;
    std::array<std::array<std::atomic<bool>, LayerSettings::slots>, 2> solos {};

public:
    Samples samples;
    Presets presets;
    juce::SharedResourcePointer<Updates> updates;

private:
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Processor)
};

} // namespace drumit
