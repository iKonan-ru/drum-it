#pragma once

#include <vector>

namespace drumit
{

// Точка, которая совпадает у удара и у сэмпла: пик первых 3 мс и место, где звук впервые дошёл до пятой его части
struct Attack
{
    int start = 0;
    float peak = 0.0f;
};
constexpr double attackMs = 3.0;
// peaks - модули отсчётов, from - где звук точно уже начался или вот-вот начнётся
template <typename At>
Attack findAttack (At&& peaks, int from, int to, int earliest)
{
    Attack found { from, 0.0f };
    for (int i = from; i < to; ++i)
        found.peak = found.peak < peaks (i) ? peaks (i) : found.peak;
    found.start = earliest;
    while (found.start < to - 1 && peaks (found.start) < 0.2f * found.peak)
        ++found.start;
    return found;
}

// Запуск сэмплов: начало удара находит OnsetDetector, здесь за 3 мс уточняются сила и точное начало
class Trigger
{
public:
    struct Hit
    {
        int ago = 0;        // отсчётов от начала удара
        float peak = 0.0f;  // пик первых 3 мс
        bool loud = false, tooSoon = false; // не тише порога; раньше Retrigger
        bool fires() const { return loud && ! tooSoon; }
    };

    void prepare (double sampleRate);
    void reset();
    // threshold - наименьший пик; retriggerMs - наименьшее время между запусками
    void set (float threshold, float retriggerMs);
    // peak - вход до обработки; true - удар распознан, запускать ли сэмплы - hit.fires()
    bool process (float peak, bool onset, Hit& hit);

private:
    double rate = 0.0;
    std::vector<float> recent;
    int mask = 0, writeAt = 0;
    int length = 1;  // отсчётов на распознавание
    int pending = 0; // осталось до решения
    int since = 0, retrigger = 0;
    float threshold = 0.0f;
};

} // namespace drumit
