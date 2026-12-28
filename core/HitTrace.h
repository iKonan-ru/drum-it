#pragma once

#include <array>
#include <atomic>

namespace drumit
{

// Громкость дорожки и удары для окна: по ним выставляется Threshold. Звуковой поток пишет, окно читает;
// если окно закрыто и места нет, новое пропускается.
class HitTrace
{
public:
    static constexpr double momentMs = 10.0;
    static constexpr float nothing = -100.0f;

    // дБ относительно обычного удара
    struct Moment
    {
        float level = nothing; // пик за этот отрезок
        float hit = nothing;   // сила удара, та самая, что сравнивается с Threshold
        bool tooSoon = false;  // раньше Retrigger после прошлого запуска
    };

    void write (const Moment& moment)
    {
        const auto at = written.load (std::memory_order_relaxed);
        if (at - taken.load (std::memory_order_acquire) >= list.size())
            return;
        list[at % list.size()] = moment;
        written.store (at + 1, std::memory_order_release);
    }

    template <typename Use>
    void read (Use&& use)
    {
        const auto end = written.load (std::memory_order_acquire);
        for (auto at = taken.load (std::memory_order_relaxed); at != end; ++at)
        {
            use (list[at % list.size()]);
            taken.store (at + 1, std::memory_order_release);
        }
    }

private:
    std::array<Moment, 256> list {};
    std::atomic<unsigned> written { 0 }, taken { 0 };
};

} // namespace drumit
