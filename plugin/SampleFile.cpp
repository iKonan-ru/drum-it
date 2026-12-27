#include "SampleFile.h"

namespace drumit
{

std::shared_ptr<const SampleFile> SampleFile::read (const juce::String& name, juce::MemoryBlock bytes, juce::String& error)
{
    juce::WavAudioFormat wav;
    const std::unique_ptr<juce::AudioFormatReader> reader (
        wav.createReaderFor (std::make_unique<juce::MemoryInputStream> (bytes, false).release(), true));

    if (reader == nullptr || reader->lengthInSamples <= 0)
        error = "The format is not supported or the file is damaged.";
    else if (reader->numChannels < 1 || reader->numChannels > 2)
        error = "Only mono and stereo files are supported.";
    else if (reader->sampleRate < 44100.0 || reader->sampleRate > 96000.0)
        error = "The sample rate must be from 44.1 to 96 kHz.";
    else if (static_cast<double> (reader->lengthInSamples) > maxSeconds * reader->sampleRate)
        error = "The file is longer than 10 seconds.";
    if (error.isNotEmpty())
        return {};

    const int length = static_cast<int> (reader->lengthInSamples), channels = static_cast<int> (reader->numChannels);
    juce::AudioBuffer<float> audio (channels, length);
    if (! reader->read (&audio, 0, length, 0, true, true))
    {
        error = "The file is damaged.";
        return {};
    }

    auto result = std::make_shared<SampleFile>();
    result->sound.channels = channels;
    result->sound.rate = reader->sampleRate;
    for (int c = 0; c < channels; ++c)
    {
        auto& out = result->sound.audio[static_cast<size_t> (c)];
        out.assign (audio.getReadPointer (c), audio.getReadPointer (c) + length);
        // в float32 могут встретиться нечисловые значения: они испортили бы весь выход
        for (auto& x : out)
            x = std::isfinite (x) ? x : 0.0f;
    }
    result->marker = findMarker (result->sound);
    result->name = name;
    result->bytes = std::move (bytes);
    return result;
}

std::shared_ptr<const SampleFile> SampleFile::read (const juce::File& file, juce::String& error)
{
    juce::MemoryBlock bytes;
    // 10 с стерео 96 кГц / 32 бита - 7,7 МБ; всё, что много больше, заведомо не подходит
    if (file.getSize() > 64 * 1024 * 1024)
        error = "The file is longer than 10 seconds.";
    else if (! file.loadFileAsData (bytes))
        error = "The file cannot be read.";
    return error.isNotEmpty() ? nullptr : read (file.getFileName(), std::move (bytes), error);
}

} // namespace drumit
