#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "Engine.h"

namespace drumit
{

// Идентификаторы параметров после первого релиза не менять: на них держатся проекты и автоматизация.
namespace id
{
inline constexpr auto mode = "mode";
inline constexpr auto input = "input";
inline constexpr auto output = "output";
inline constexpr auto link = "link";
inline constexpr auto autoGain = "auto_gain";
inline constexpr auto quality = "quality";
inline constexpr auto bypass = "bypass";
} // namespace id

juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

// режимы и их ручки по-английски, как в окне и в списке параметров DAW; mode - номер drumit::Mode от 1
juce::StringArray modeNames();
juce::StringArray macroNames (int mode);
// идентификатор параметра режима: (1, "Amount") -> "kick_amount"
juce::String modeId (int mode, const juce::String& part);
// (1, 0, "Pitch") -> "kick_layer_1_pitch"
juce::String layerId (int mode, int slot, const juce::String& part);
inline bool hasLayers (int mode) { return mode == static_cast<int> (Mode::kick) || mode == static_cast<int> (Mode::snare); }

// значения параметров одного режима для аудиопотока; character, autoBalance и adaptiveEq есть не у всех
struct ModeValues
{
    std::atomic<float>* amount = nullptr;
    std::array<std::atomic<float>*, 5> macros {};
    std::atomic<float>* character = nullptr;
    std::atomic<float>* autoBalance = nullptr;
    std::atomic<float>* adaptiveEq = nullptr;

    // сэмплы Kick и Snare; у остальных - пусто
    struct Slot
    {
        std::atomic<float>*level = nullptr, *pitch = nullptr, *offset = nullptr, *invert = nullptr, *mute = nullptr;
    };
    std::atomic<float>*layer = nullptr, *dynamics = nullptr, *threshold = nullptr, *retrigger = nullptr;
    std::array<Slot, LayerSettings::slots> slots {};
};

// по номеру drumit::Mode; для Mode::none - пусто
std::array<ModeValues, 5> modeValues (const juce::AudioProcessorValueTreeState&);

} // namespace drumit
