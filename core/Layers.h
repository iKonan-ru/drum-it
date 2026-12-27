#pragma once

#include <array>
#include <atomic>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

#include "Ramp.h"
#include "Settings.h"
#include "Sound.h"

namespace drumit
{

// Проигрыватель сэмплов одного режима: три слота, до 8 голосов на слот.
// Звуки готовит другой поток, аудиопоток только забирает указатель.
class Layers
{
public:
    static constexpr int slots = LayerSettings::slots;

    void prepare (double sampleRate);
    void reset();

    // не из аудиопотока; звук уже в частоте проекта, пустой указатель - слот свободен
    void setSound (int slot, std::shared_ptr<const Sound> sound);
    void audition (int slot) { wantsAudition[static_cast<size_t> (slot)].store (true); }
    // сколько раз слот прозвучал: для лампы в окне
    int plays (int slot) const { return played[static_cast<size_t> (slot)].load (std::memory_order_relaxed); }

    // из аудиопотока, раз в controlStep; ownGain - громкость прослушивания
    void update (const LayerSettings& settings, float ownGain, bool snap);
    // untilMarker - через сколько отсчётов должен прозвучать маркер
    void trigger (int untilMarker, float gain);
    // добавляет к sum; false - ничего не звучит
    bool process (float* sum, int channels);

private:
    // каждая замена - новая запись: по номеру видно, что прежние записи больше никто не слушает
    struct Entry
    {
        std::shared_ptr<const Sound> sound;
        int number = 0;
    };
    struct Voice
    {
        const Sound* sound = nullptr;
        int slot = 0, at = 0, wait = 0, fadeIn = 0, fadeInLeft = 0, fadeOutLeft = -1;
        float gain = 0.0f;
        bool alone = false; // прослушивание: Mute и Solo не действуют
    };
    struct Slot
    {
        std::atomic<const Entry*> wanted { nullptr };
        std::atomic<int> settled { 0 };
        std::vector<std::unique_ptr<Entry>> entries;
        int count = 0;
        const Entry* current = nullptr; // аудиопоток
        Ramp gain, audible;
        int offset = 0;
    };

    void start (int slot, int untilMarker, float gain, bool alone);
    void fadeOut (Voice& voice) const;
    static float loudness (const Voice& voice);

    double rate = 0.0;
    int fadeLength = 1;
    std::mutex editing;
    std::array<Slot, slots> list;
    std::array<Voice, 30> voices; // 8 на слот и угасающие
    int active = 0;
    std::array<std::atomic<bool>, slots> wantsAudition {};
    std::array<std::atomic<int>, slots> played {};
};

} // namespace drumit
