#pragma once

#include <array>
#include <vector>

namespace drumit
{

// Звук сэмпла: исходный или пересчитанный под частоту проекта и высоту
struct Sound
{
    std::array<std::vector<float>, 2> audio;
    int channels = 0;
    double rate = 0.0;
    int marker = 0; // отсчёт, который совпадёт с началом удара
    // низ первых 60 мс от маркера: по нему выбирается полярность; пусто - не выбирается
    std::vector<float> body;

    int length() const { return static_cast<int> (audio[0].size()); }
};

// начало атаки в отсчётах, по тому же правилу, что и у живого удара
double findMarker (const Sound& source);
// высота меняется вместе с длиной; marker - в отсчётах source, в результате он попадает ровно на отсчёт
Sound renderSound (const Sound& source, double marker, double rate, double semitones);
// заполняет body полосой, где у барабана тело
void findBody (Sound& sound, double lowHz, double highHz);

} // namespace drumit
