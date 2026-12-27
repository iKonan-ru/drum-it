#pragma once

#include <array>

#include "Pitch.h"
#include "Settings.h"

namespace drumit
{

// Подстройка эквализации под тон бочки (ТЗ, 6.1): куда поставить полку Depth и полосу гула
class KickTone
{
public:
    void prepare (double sampleRate);
    // текущий удар забывается, найденный тон остаётся
    void reset();
    void process (const float* key, int channels, bool onset);
    // раз в controlStep
    void update (bool adaptive, int samples, bool restart);

    // куда встаёт полка Depth при найденном тоне; 0 - тон неизвестен или подстройка выключена
    static double depthFor (float toneHz);
    double depthHz() const { return depth; }
    double mudHz() const { return mud; }

    // найденный тон, 0 - ещё нет; хранится в проекте
    float found() const { return tone; }
    void restore (float hz);

private:
    void add (float hz);

    double rate = 0.0;
    Pitch pitch;
    std::array<float, 8> last {};
    size_t count = 0, next = 0;
    float tone = 0.0f;
    bool on = true, hurry = false;
    double depth = 70.0, mud = 260.0;
};

} // namespace drumit
