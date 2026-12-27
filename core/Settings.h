#pragma once

#include <array>

namespace drumit
{

// порядок хранится в проектах DAW: новые режимы - только в конец
enum class Mode { none, kick, snare, hiHat, toms, overheads, room, percussion, drumBus };

// сэмплы Kick и Snare
struct LayerSettings
{
    static constexpr int slots = 3;
    static constexpr float silentDb = -60.5f; // ниже - тишина

    struct Slot
    {
        float levelDb = 0.0f;
        float offsetMs = 0.0f;
        bool invert = false, mute = false, solo = false;
        bool operator== (const Slot&) const = default;
    };
    float levelDb = -15.0f;
    float dynamics = 80.0f;    // %
    float thresholdDb = -20.0f; // относительно обычного удара
    float retriggerMs = 35.0f;
    std::array<Slot, slots> slot {};

    bool operator== (const LayerSettings&) const = default;
};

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
    LayerSettings layers;    // Kick и Snare

    bool operator== (const Settings&) const = default;
};

} // namespace drumit
