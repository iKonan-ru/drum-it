#pragma once

#include <array>

namespace drumit
{

// порядок хранится в проектах DAW: новые режимы - только в конец
enum class Mode { none, kick, snare, hiHat, toms, overheads, room, percussion, drumBus };

struct Settings
{
    Mode mode = Mode::none;
    float inputDb = 0.0f;
    float outputDb = 0.0f;
    bool bypass = false;
    bool autoGain = true;
    bool highQuality = false;
    // текущий режим: проценты, порядок ручек - как в таблицах ТЗ
    float amount = 50.0f;
    std::array<float, 5> macros { 50.0f, 50.0f, 50.0f, 50.0f, 50.0f };
    int character = 0;
    bool autoBalance = true; // Toms
    bool adaptiveEq = true;  // Kick

    bool operator== (const Settings&) const = default;
};

} // namespace drumit
