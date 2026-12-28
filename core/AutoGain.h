#pragma once

#include <array>

#include "Filter.h"

namespace drumit
{

// Автогромкость: сравнивает громкость до и после обработки и возвращает её к исходной, до +-18 дБ.
// Громкость - по кривой K из BS.1770, как в измерителях LUFS. В паузах оценка замирает.
class AutoGain
{
public:
    void prepare (double sampleRate);
    // начать заново: новый режим
    void restart();
    // значение из проекта: считается уже найденным
    void restore (float db);
    // ручки повернули - снова быстрая подстройка
    void hurry() { settled = false; }

    // level - множитель выравнивания: порог тишины не зависит от громкости дорожки
    void measure (const float* before, const float* after, int channels, float level);
    // раз в samples отсчётов
    void adapt (int samples);
    float correctionDb() const { return correction; }

private:
    struct Meter
    {
        Filter shelf, cut;
        double power (const float* frame, int channels);
    };

    double rate = 0.0;
    Meter meterBefore, meterAfter;
    double gate = 0.0, gateStep = 0.0, windowStep = 0.0;
    double powerBefore = 0.0, powerAfter = 0.0;
    float correction = 0.0f;
    int heard = 0; // отсчётов активной игры с начала оценки
    bool settled = false;
};

} // namespace drumit
