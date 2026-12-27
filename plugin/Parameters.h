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

// значения параметров одного режима для аудиопотока; character, autoBalance и adaptiveEq есть не у всех
struct ModeValues
{
    std::atomic<float>* amount = nullptr;
    std::array<std::atomic<float>*, 5> macros {};
    std::atomic<float>* character = nullptr;
    std::atomic<float>* autoBalance = nullptr;
    std::atomic<float>* adaptiveEq = nullptr;
};

// по номеру drumit::Mode; для Mode::none - пусто
std::array<ModeValues, 9> modeValues (const juce::AudioProcessorValueTreeState&);

} // namespace drumit
