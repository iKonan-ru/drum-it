#pragma once

#include <algorithm>

namespace drumit
{

// плавное изменение за 20 мс; в конце значение точно равно цели
class Ramp
{
public:
    void prepare (double sampleRate)
    {
        length = std::max (1, static_cast<int> (sampleRate * 0.020));
        snap (goal);
    }

    void set (float target)
    {
        if (target == goal)
            return;

        goal = target;
        left = length;
        step = (goal - current) / static_cast<float> (length);
    }

    void snap (float target)
    {
        current = goal = target;
        left = 0;
    }

    float next()
    {
        if (left > 0)
            current = --left == 0 ? goal : current + step;

        return current;
    }

    float value() const { return current; }
    bool moving() const { return left > 0; }

private:
    float current = 0.0f, goal = 0.0f, step = 0.0f;
    int length = 1, left = 0;
};

} // namespace drumit
