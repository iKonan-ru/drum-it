#include "HitLevel.h"

#include <algorithm>
#include <cmath>

namespace drumit
{

namespace
{
constexpr float quietest = -60.0f, highest = 24.0f; // внутри DAW звук бывает и громче 0 dBFS
constexpr float surpriseDb = 9.0f;
constexpr float farDb = 15.0f; // тише обычного удара на столько - наводка или призрачный удар
constexpr int learningHits = 8;

float toDb (float peak) { return 20.0f * std::log10 (std::max (peak, 1.0e-6f)); }
} // namespace

void HitLevel::prepare (double sampleRate)
{
    rate = sampleRate;
    reset();
}

void HitLevel::reset()
{
    left = 0;
    loudest = 0.0f;
    jumping = false;
    sinceHit = interval = 0;
}

void HitLevel::restore (float peakDb)
{
    reset();
    hits = peakDb == 0.0f ? 0 : learningHits;
    count = next = 0;
    found = 0.0f;
    if (hits > 0)
        setFound (peakDb);
}

void HitLevel::setFound (float db)
{
    found = std::clamp (db, quietest, highest);
    // 0 занят под "не найдено"
    if (std::abs (found) < 0.05f)
        found = -0.05f;
    surprise = std::pow (10.0f, (found + surpriseDb) / 20.0f);
}

float HitLevel::gainDb() const
{
    return found == 0.0f ? 0.0f : reference - found;
}

void HitLevel::process (float peak, bool onset)
{
    const auto second = static_cast<int> (rate);
    if (sinceHit < second)
        ++sinceHit;

    // до этого звучала только наводка: ждать конца удара нельзя, иначе он попадёт в обработку перегруженным
    // так же начинается и самый первый удар: его громкость нужна сразу, а не после замера
    const bool jump = hits > 0 ? peak > surprise : onset;
    if (jump)
    {
        jumping = true;
        hits = 1;
    }
    // пока такой удар нарастает, громкость идёт прямо за ним
    if (jump || (jumping && peak > loudest))
        setFound (toDb (peak));

    if (onset || (jump && left == 0))
    {
        if (left > 0 && ! jumping)
            finishHit();
        interval = sinceHit;
        sinceHit = 0;
        left = static_cast<int> (rate * 0.015);
        if (! jumping)
            loudest = 0.0f;
    }

    if (left > 0)
    {
        loudest = std::max (loudest, peak);
        if (--left == 0)
            finishHit();
    }
}

float HitLevel::usual (float hit)
{
    recent[next] = hit;
    next = (next + 1) % recent.size();
    count = std::min (count + 1, recent.size());

    auto sorted = recent;
    std::sort (sorted.begin(), sorted.begin() + static_cast<std::ptrdiff_t> (count));
    return sorted[(count - 1) * 2 / 3];
}

void HitLevel::finishHit()
{
    const float hit = toDb (loudest);
    loudest = 0.0f;

    if (hits == 0 || jumping)
    {
        setFound (hit);
        count = next = 0;
        usual (hit);
        hits = 1;
        jumping = false;
        return;
    }

    // частые удары весят меньше: скорость зависит от времени, а не от плотности партии
    const float weight = std::min (1.0f, 2.0f * static_cast<float> (interval / rate));

    if (hit < found - farDb)
    {
        setFound (found - 0.05f * weight);
        return;
    }

    // акценты и тихие удары эту громкость почти не двигают
    const float distance = usual (hit) - found;
    if (hits < learningHits)
    {
        ++hits;
        setFound (found + distance);
    }
    else
        setFound (found + std::clamp (distance, -0.1f, 0.2f) * weight);
}

} // namespace drumit
