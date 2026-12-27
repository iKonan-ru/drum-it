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

} // namespace drumit
