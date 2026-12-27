#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace drumit::ui
{

// Снимок корпуса с ручками, уменьшенный ровно до физических пикселей окна
class Artwork
{
public:
    static constexpr int width = 960, height = 908;

    // scale - физических пикселей на точку
    void load (float scale);
    float scale() const { return loaded; }

    juce::Image body;  // корпус с ручками
    juce::Image plain; // без больших ручек: первый запуск и Bypass

private:
    float loaded = 0.0f;
};

// Торец ручки. Блики света неподвижны, риски шлифовки поворачиваются вместе с ручкой.
class Metal
{
public:
    Metal();

    // профиль света: 0 - Amount, 1...4 - ручки режима, 5 и 6 - Input и Output; turn - поворот, радианы
    void draw (juce::Image& image, juce::Point<float> centre, float radius, float scale, int light, float turn) const;

private:
    static constexpr int around = 2048, rows = 264;
    std::vector<float> lights; // профили * around * 3
    std::vector<int> shift;    // наклон риски сдвигает блик
    std::vector<float> grit;   // яркость риски
    std::vector<int> warp;
};

} // namespace drumit::ui
