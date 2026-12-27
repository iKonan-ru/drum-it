#include "KickTone.h"

#include <algorithm>
#include <cmath>

namespace drumit
{

namespace
{
constexpr double fixedDepth = 70.0, fixedMud = 260.0;
constexpr size_t enough = 4;                          // уверенных ударов до начала подстройки
constexpr float semitone = 1.0594631f;
constexpr double calmSpeed = 1.0, switchSpeed = 48.0; // полутонов в секунду: слежение и включение

double toward (double now, double goal, double semitones)
{
    const double most = std::exp2 (semitones / 12.0);
    return std::clamp (goal, now / most, now * most);
}
} // namespace

void KickTone::prepare (double sampleRate)
{
    rate = sampleRate;
    pitch.prepare (sampleRate, { 40.0, 110.0, 10.0, 100.0 });
}

void KickTone::reset() { pitch.reset(); }

void KickTone::restore (float hz)
{
    tone = hz >= 40.0f && hz <= 110.0f ? hz : 0.0f;
    count = next = 0;
    hurry = true;
}

void KickTone::process (const float* key, int channels, bool onset)
{
    if (onset)
        pitch.start();
    if (pitch.process (key, channels) && pitch.hz > 0.0f)
        add (pitch.hz);
}

void KickTone::add (float hz)
{
    last[next] = hz;
    next = (next + 1) % last.size();
    count = std::min (count + 1, last.size());
    if (count < enough)
        return;

    auto sorted = last;
    std::fill (sorted.begin() + static_cast<std::ptrdiff_t> (count), sorted.end(), 1.0e6f);
    std::sort (sorted.begin(), sorted.end());
    const float median = 0.5f * (sorted[(count - 1) / 2] + sorted[count / 2]);

    // меньше полутона - обычный разброс ударов
    if (tone <= 0.0f || std::max (median / tone, tone / median) > semitone)
        tone = median;
}

double KickTone::depthFor (float toneHz)
{
    return toneHz > 0.0f ? std::clamp (1.3 * static_cast<double> (toneHz), 55.0, 140.0) : fixedDepth;
}

void KickTone::update (bool adaptive, int samples, bool restart)
{
    if (adaptive != on)
        hurry = true;
    on = adaptive;

    const bool follow = on && tone > 0.0f;
    const double depthGoal = depthFor (follow ? tone : 0.0f);
    const double mudGoal = follow ? std::clamp (4.7 * static_cast<double> (tone), 200.0, 350.0) : fixedMud;

    if (restart)
    {
        depth = depthGoal;
        mud = mudGoal;
    }
    const double step = (hurry ? switchSpeed : calmSpeed) * samples / rate;
    depth = toward (depth, depthGoal, step);
    mud = toward (mud, mudGoal, step);
    if (depth == depthGoal && mud == mudGoal)
        hurry = false;
}

} // namespace drumit
