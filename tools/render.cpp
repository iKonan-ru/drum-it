// Прогон WAV через обработку Drum/IT без DAW: "до и после" и измерения.

#include <iostream>

#include <juce_audio_formats/juce_audio_formats.h>

#include "Engine.h"
#include "SampleFile.h"

namespace
{
constexpr auto help = R"(drumit-render <режим> <вход.wav> <выход.wav> [ключи]
  режимы: kick snare hihat toms overheads room percussion drumbus
  --amount 50            Amount, %
  --macros 50,50,50,50   ручки режима по порядку, %
  --character 0          характер: 0, 1 или 2 (без ключа - как у нового плагина)
  --input 0 --output 0   дБ
  --no-auto-gain --no-adaptive-eq --no-auto-balance --high-quality
  --layer сэмпл.wav      сэмпл под живым звуком, до трёх раз (kick, snare)
  --layer-level -15      общая громкость сэмплов, дБ
  --once                 один проход, как при первом запуске. Без ключа сначала идёт проход
                         вхолостую: плагин в проекте уже слышал дорожку
)";

int fail (const juce::String& text)
{
    std::cerr << text << "\n";
    return 1;
}

float peakDb (const juce::AudioBuffer<float>& audio)
{
    return juce::Decibels::gainToDecibels (audio.getMagnitude (0, audio.getNumSamples()));
}
} // namespace

int main (int argc, char** argv)
{
    using namespace drumit;
    juce::StringArray texts;
    for (int i = 1; i < argc; ++i)
        texts.add (juce::String::fromUTF8 (argv[i]));
    const juce::ArgumentList args ({}, texts);
    const juce::StringArray modes { "none", "kick", "snare", "hihat", "toms", "overheads", "room", "percussion", "drumbus" };

    Settings settings;
    const int mode = argc < 4 ? 0 : modes.indexOf (args[0].text);
    if (mode <= 0)
        return fail (juce::String::fromUTF8 (help));
    settings.mode = static_cast<Mode> (mode);
    settings.character = settings.mode == Mode::snare ? 1 : 0;

    bool once = false;
    std::vector<std::shared_ptr<const SampleFile>> samples;
    settings.layers.retriggerMs = settings.mode == Mode::snare ? 24.0f : 35.0f;
    for (int i = 3; i < args.size(); ++i)
    {
        const auto key = args[i].text;
        const auto value = [&] { return ++i < args.size() ? args[i].text : juce::String(); };

        if (key == "--amount")
            settings.amount = juce::jlimit (0.0f, 100.0f, value().getFloatValue());
        else if (key == "--input")
            settings.inputDb = value().getFloatValue();
        else if (key == "--output")
            settings.outputDb = value().getFloatValue();
        else if (key == "--character")
            settings.character = juce::jlimit (0, 2, value().getIntValue());
        else if (key == "--macros")
        {
            const auto list = juce::StringArray::fromTokens (value(), ",", "");
            for (size_t m = 0; m < settings.macros.size() && static_cast<int> (m) < list.size(); ++m)
                settings.macros[m] = juce::jlimit (0.0f, 100.0f, list[static_cast<int> (m)].getFloatValue());
        }
        else if (key == "--no-auto-gain")
            settings.autoGain = false;
        else if (key == "--no-adaptive-eq")
            settings.adaptiveEq = false;
        else if (key == "--no-auto-balance")
            settings.autoBalance = false;
        else if (key == "--high-quality")
            settings.highQuality = true;
        else if (key == "--layer")
        {
            const auto name = value();
            juce::String error;
            auto sample = SampleFile::read (juce::File::getCurrentWorkingDirectory().getChildFile (name), error);
            if (sample == nullptr)
                return fail (name + ": " + error);
            samples.push_back (std::move (sample));
        }
        else if (key == "--layer-level")
            settings.layers.levelDb = value().getFloatValue();
        else if (key == "--once")
            once = true;
        else
            return fail (juce::String::fromUTF8 ("неизвестный ключ: ") + key);
    }

    if (! samples.empty() && settings.mode != Mode::kick && settings.mode != Mode::snare)
        return fail (juce::String::fromUTF8 ("сэмплы есть только у kick и snare"));
    if (samples.size() > static_cast<size_t> (LayerSettings::slots))
        return fail (juce::String::fromUTF8 ("сэмплов может быть не больше трёх"));

    const auto inFile = args[1].resolveAsFile(), outFile = args[2].resolveAsFile();
    if (inFile == outFile)
        return fail (juce::String::fromUTF8 ("выход совпадает с входом"));

    juce::WavAudioFormat wav;
    auto input = inFile.createInputStream();
    const std::unique_ptr<juce::AudioFormatReader> reader (input == nullptr ? nullptr : wav.createReaderFor (input.release(), true));
    if (reader == nullptr)
        return fail (juce::String::fromUTF8 ("не читается: ") + inFile.getFullPathName());

    const int channels = juce::jmin (Engine::maxChannels, static_cast<int> (reader->numChannels));
    const int length = static_cast<int> (reader->lengthInSamples);
    const int latency = Engine::latency (settings.mode, reader->sampleRate);
    juce::AudioBuffer<float> source (channels, length + latency), audio;
    source.clear();
    reader->read (&source, 0, length, 0, true, channels > 1);

    Engine engine;
    engine.prepare (reader->sampleRate);
    for (size_t i = 0; i < samples.size(); ++i)
    {
        auto sound = std::make_shared<Sound> (renderSound (samples[i]->sound, samples[i]->marker, reader->sampleRate, 0.0));
        settings.mode == Mode::kick ? findBody (*sound, 40.0, 200.0) : findBody (*sound, 120.0, 400.0);
        engine.layersOf (settings.mode).setSound (static_cast<int> (i), std::move (sound));
    }
    float deepest = 0.0f;
    for (int pass = once ? 1 : 0; pass < 2; ++pass)
    {
        const juce::ScopedNoDenormals noDenormals;
        audio.makeCopyOf (source);
        engine.reset();
        deepest = 0.0f;
        constexpr int block = 256;
        for (int at = 0; at < audio.getNumSamples(); at += block)
        {
            float* part[Engine::maxChannels] {};
            for (int c = 0; c < channels; ++c)
                part[c] = audio.getWritePointer (c, at);
            engine.process (part, channels, juce::jmin (block, audio.getNumSamples() - at), settings);
            deepest = juce::jmax (deepest, engine.reductionDb());
        }
    }

    // задержка режима убрана: выход совпадает с входом по времени
    outFile.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = outFile.createOutputStream();
    const auto writer = stream == nullptr ? nullptr
                                          : wav.createWriterFor (stream, juce::AudioFormatWriterOptions()
                                                                             .withSampleRate (reader->sampleRate)
                                                                             .withNumChannels (channels)
                                                                             .withBitsPerSample (24));
    if (writer == nullptr || ! writer->writeFromAudioSampleBuffer (audio, latency, length))
        return fail (juce::String::fromUTF8 ("не записывается: ") + outFile.getFullPathName());

    std::cout << modes[mode] << juce::String::fromUTF8 (": обычный удар ") << juce::String (engine.hitLevelDb(), 1)
              << juce::String::fromUTF8 (" dBFS, подавление до ") << juce::String (deepest, 1)
              << juce::String::fromUTF8 (" дБ, Auto Gain ") << juce::String (engine.autoGainDb(), 1)
              << juce::String::fromUTF8 (" дБ, пик ") << juce::String (peakDb (source), 1) << " -> "
              << juce::String (peakDb (audio), 1) << " dBFS";
    if (settings.mode == Mode::kick)
        std::cout << juce::String::fromUTF8 (", тон ") << juce::String (engine.kickToneHz(), 1) << juce::String::fromUTF8 (" Гц");
    std::cout << "\n";
    return 0;
}
