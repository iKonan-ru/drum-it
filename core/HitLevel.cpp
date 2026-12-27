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
    const bool jump = hits > 0 && peak > surprise;
    if (jump)
    {
        jumping = true;
        hits = 1;
        setFound (toDb (peak) - surpriseDb * 0.5f);
    }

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

void HitLevel::finishHit()
{
    const float hit = toDb (loudest);
    loudest = 0.0f;

    if (hits == 0 || jumping)
    {
        setFound (hit);
        hits = 1;
        jumping = false;
        return;
    }

    const float distance = hit - found;
    // частые удары весят меньше: скорость зависит от времени, а не от плотности партии
    const float weight = std::min (1.0f, 2.0f * static_cast<float> (interval / rate));

    if (distance < -farDb)
        setFound (found - 0.05f * weight);
    else if (hits < learningHits)
    {
        ++hits;
        setFound (found + distance * (distance > 0.0f ? 0.5f : 0.25f));
    }
    else
        // уровень, выше которого около трети ударов: акценты и тихие удары его почти не двигают
        setFound (found + (distance > 0.0f ? std::min (distance, 0.2f) : std::max (distance, -0.1f)) * weight);
}

} // namespace drumit
