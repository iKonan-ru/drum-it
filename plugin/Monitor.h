#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

namespace drumit
{

// Что окно узнаёт о звуке. Звуковой поток только копирует отсчёты и пики; всё остальное считает окно.
class Monitor
{
public:
    std::atomic<bool> wanted { false }; // графики открыты
    std::atomic<float> inputPeak { 0.0f }, outputPeak { 0.0f };

    void before (const juce::AudioBuffer<float>& audio, float inputGain)
    {
        raise (inputPeak, peak (audio) * inputGain);
        const int frames = audio.getNumSamples();
        writing = wanted.load (std::memory_order_relaxed) && fifo.getFreeSpace() >= frames;
        if (writing)
        {
            fifo.prepareToWrite (frames, start1, size1, start2, size2);
            copy (audio, input);
        }
    }

    void after (const juce::AudioBuffer<float>& audio)
    {
        raise (outputPeak, peak (audio));
        if (writing)
        {
            copy (audio, output);
            fifo.finishedWrite (size1 + size2);
        }
    }

    // из потока окна: use (вход, выход)
    template <typename Use>
    void read (Use&& use)
    {
        const auto scope = fifo.read (fifo.getNumReady());
        scope.forEach ([&] (int i) { use (input[static_cast<size_t> (i)], output[static_cast<size_t> (i)]); });
    }

private:
    static constexpr int size = 1 << 15;

    static float peak (const juce::AudioBuffer<float>& audio)
    {
        return audio.getNumSamples() > 0 ? audio.getMagnitude (0, audio.getNumSamples()) : 0.0f;
    }

    static void raise (std::atomic<float>& shown, float value)
    {
        if (value > shown.load (std::memory_order_relaxed))
            shown.store (value, std::memory_order_relaxed);
    }

    // середина стерео
    void copy (const juce::AudioBuffer<float>& audio, std::array<float, size>& to) const
    {
        const int channels = audio.getNumChannels();
        const float part = 1.0f / static_cast<float> (juce::jmax (1, channels));
        const auto fill = [&] (int start, int count, int from) {
            juce::FloatVectorOperations::clear (to.data() + start, count);
            for (int c = 0; c < channels; ++c)
                juce::FloatVectorOperations::addWithMultiply (to.data() + start, audio.getReadPointer (c, from), part, count);
        };
        if (size1 > 0)
            fill (start1, size1, 0);
        if (size2 > 0)
            fill (start2, size2, size1);
    }

    juce::AbstractFifo fifo { size };
    std::array<float, size> input {}, output {};
    int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
    bool writing = false;
};

} // namespace drumit
