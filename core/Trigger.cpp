#include "Trigger.h"

#include <algorithm>

namespace drumit
{

void Trigger::prepare (double sampleRate)
{
    rate = sampleRate;
    length = static_cast<int> (sampleRate * attackMs / 1000.0);
    int size = 1;
    while (size < 2 * length)
        size *= 2;
    recent.assign (static_cast<size_t> (size), 0.0f);
    mask = size - 1;
    reset();
}

void Trigger::reset()
{
    std::fill (recent.begin(), recent.end(), 0.0f);
    writeAt = pending = 0;
    since = static_cast<int> (rate);
}

void Trigger::set (float newThreshold, float retriggerMs)
{
    threshold = newThreshold;
    retrigger = static_cast<int> (rate * static_cast<double> (retriggerMs) / 1000.0);
}

bool Trigger::process (float peak, bool onset, Hit& hit)
{
    writeAt = (writeAt + 1) & mask;
    recent[static_cast<size_t> (writeAt)] = peak;
    if (since < static_cast<int> (rate))
        ++since;

    if (onset && pending == 0)
        pending = length;
    if (pending == 0 || --pending > 0)
        return false;

    // время идёт назад от текущего отсчёта: детектор замечает удар чуть позже начала
    const auto at = [this] (int i) { return recent[static_cast<size_t> ((writeAt + i) & mask)]; };
    const auto attack = findAttack (at, 1 - length, 1, 1 - length - static_cast<int> (rate * 0.001));
    if (attack.peak < threshold || since + attack.start < retrigger)
        return false;

    hit = { -attack.start, attack.peak };
    since = hit.ago;
    return true;
}

} // namespace drumit
