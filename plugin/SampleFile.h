#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

#include "Sound.h"

namespace drumit
{

// Прочитанный WAV: исходные байты уходят в проект, звук - в обработку
struct SampleFile
{
    static constexpr double maxSeconds = 10.0;

    juce::String name;
    juce::MemoryBlock bytes;
    Sound sound;
    double marker = 0.0; // найденное начало атаки, отсчёты

    double toMs (double samples) const { return samples * 1000.0 / sound.rate; }

    // пусто - файл не подходит; причина по-английски - в error
    static std::shared_ptr<const SampleFile> read (const juce::String& name, juce::MemoryBlock bytes, juce::String& error);
    static std::shared_ptr<const SampleFile> read (const juce::File& file, juce::String& error);
};

} // namespace drumit
