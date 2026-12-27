#include "Space.h"

#include <algorithm>
#include <cmath>

namespace drumit
{

namespace
{
// взаимно простые в отсчётах на 48 кГц: отражения не складываются в тон
constexpr std::array<double, 8> loopMs { 7.479, 9.104, 11.271, 13.104, 15.896, 18.479, 21.604, 24.854 };
constexpr std::array<double, 3> diffuserMs { 1.313, 2.979, 4.646 };
constexpr float diffusion = 0.6f;
constexpr double longestPreDelayMs = 20.0;
constexpr float silence = 1.0e-10f; // -100 дБ
} // namespace

void Space::Delay::prepare (size_t length)
{
    data.assign (std::max (length, size_t { 1 }), 0.0f);
    at = 0;
}

void Space::Delay::clear() { std::fill (data.begin(), data.end(), 0.0f); }

float Space::Delay::swap (float x)
{
    const float old = data[at];
    data[at] = x;
    at = at + 1 == data.size() ? 0 : at + 1;
    return old;
}

void Space::prepare (double sampleRate)
{
    rate = sampleRate;
    const auto samples = [&] (double ms) { return static_cast<size_t> (std::lround (ms * sampleRate / 1000.0)); };

    for (size_t i = 0; i < lines; ++i)
        loop[i].prepare (samples (loopMs[i]));
    for (size_t c = 0; c < 2; ++c)
    {
        waiting[c].assign (samples (longestPreDelayMs) + 1, 0.0f);
        // правый канал чуть короче: стерео без сдвига высоты
        for (size_t i = 0; i < diffuserMs.size(); ++i)
            diffusers[c][i].prepare (samples (diffuserMs[i] * (c == 0 ? 1.0 : 0.93)));
    }

    amount.prepare (sampleRate);
    low.set (Shape::highPass, sampleRate, 180.0, 0.7, 0.0, 0);
    high.set (Shape::lowPass, sampleRate, 7000.0, 0.7, 0.0, 0);
    // верх в стенах гаснет быстрее
    damping = static_cast<float> (std::exp (-2.0 * 3.14159265358979323846 * 6000.0 / sampleRate));
    energyStep = static_cast<float> (1.0 - std::exp (-1.0 / (0.050 * sampleRate)));
    decay = 0.0f;
    reset();
}

void Space::reset()
{
    for (auto& line : loop)
        line.clear();
    for (size_t c = 0; c < 2; ++c)
    {
        std::fill (waiting[c].begin(), waiting[c].end(), 0.0f);
        for (auto& diffuser : diffusers[c])
            diffuser.clear();
    }
    damped = {};
    low.reset();
    high.reset();
    waitAt = 0;
    energy = 0.0f;
    quiet = 0;
    sleeping = true;
}

void Space::set (float newAmount, float decaySeconds, float newPreDelayMs, bool snap)
{
    snap ? amount.snap (newAmount) : amount.set (newAmount);

    if (decaySeconds == decay && newPreDelayMs == preDelayMs)
        return;

    decay = decaySeconds;
    preDelayMs = newPreDelayMs;
    waitLength = std::max (size_t { 1 }, static_cast<size_t> (std::lround (preDelayMs * rate / 1000.0)));

    // каждая линия теряет 60 дБ за время спада; громкость возврата от него не зависит
    double sum = 0.0;
    for (size_t i = 0; i < lines; ++i)
    {
        const double gain = std::pow (10.0, -3.0 * loopMs[i] / 1000.0 / decay);
        gains[i] = static_cast<float> (gain);
        sum += gain * gain;
    }
    const double kept = sum / lines;
    // 1,2 возвращает то, что на средних частотах съедает затухание верха
    level = static_cast<float> (1.2 * std::sqrt (1.0 - kept));
}

void Space::process (float* frame, int channels)
{
    const float part = amount.next();
    if (part == 0.0f && ! amount.moving())
    {
        if (! sleeping)
            reset();
        return;
    }

    std::array<float, 2> in {};
    float peak = 0.0f;
    for (int c = 0; c < channels; ++c)
    {
        in[static_cast<size_t> (c)] = frame[c];
        peak = std::max (peak, std::abs (frame[c]));
    }
    if (channels == 1)
        in[1] = in[0];

    if (sleeping && peak < 1.0e-5f)
        return;
    sleeping = false;

    // предзадержка и размытие
    const size_t length = waiting[0].size();
    for (size_t c = 0; c < 2; ++c)
    {
        waiting[c][waitAt] = in[c];
        float x = waiting[c][(waitAt + length - waitLength) % length];
        for (auto& diffuser : diffusers[c])
        {
            const float old = diffuser.data[diffuser.at];
            const float inner = x + diffusion * old;
            x = old - diffusion * inner;
            diffuser.swap (inner);
        }
        in[c] = x;
    }
    waitAt = waitAt + 1 == length ? 0 : waitAt + 1;

    std::array<float, lines> out {};
    float sum = 0.0f;
    for (size_t i = 0; i < lines; ++i)
    {
        const float x = loop[i].data[loop[i].at];
        damped[i] = x + (damped[i] - x) * damping;
        out[i] = damped[i] * gains[i];
        sum += out[i];
    }

    // отражение Хаусхолдера сохраняет энергию: спад задают только gains
    sum *= 2.0f / static_cast<float> (lines);
    std::array<float, 2> wet {};
    for (size_t i = 0; i < lines; ++i)
    {
        const float feed = (i % 4 < 2 ? 0.5f : -0.5f) * in[i % 2];
        loop[i].swap (out[i] - sum + feed);
        wet[i % 2] += (i % 4 < 2 ? 1.0f : -1.0f) * out[i];
    }

    for (int c = 0; c < channels; ++c)
    {
        const auto i = static_cast<size_t> (c);
        float x = channels == 1 ? (wet[0] + wet[1]) * 0.70710678f : wet[i];
        x = high.process (i, low.process (i, x * level));
        energy += (x * x - energy) * energyStep;
        frame[c] += part * x;
    }

    // звук ещё может быть внутри линий, поэтому тишина должна продержаться дольше самой длинной
    quiet = energy < silence && peak < 1.0e-5f ? quiet + 1 : 0;
    if (quiet > static_cast<int> (rate * 0.1))
        reset();
}

} // namespace drumit
