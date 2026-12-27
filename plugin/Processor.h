#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "Engine.h"
#include "Parameters.h"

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
    double getTailLengthSeconds() const override { return 1.0; } // отзвук комнаты

    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void prepareToPlay (double sampleRate, int maximumBlock) override;
    void releaseResources() override {}
    void reset() override { engine.reset(); }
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

private:
    void parameterChanged (const juce::String&, float) override;
    void handleAsyncUpdate() override;
    Settings settings() const;

    juce::AudioProcessorValueTreeState state;
    std::atomic<float>& mode;
    std::atomic<float>& input;
    std::atomic<float>& output;
    std::atomic<float>& bypass;
    std::atomic<float>& autoGain;
    std::atomic<float>& quality;
    std::array<ModeValues, 9> values;
    Engine engine;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Processor)
};

} // namespace drumit
