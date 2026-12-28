#pragma once

#include <juce_dsp/juce_dsp.h>

#include "../Processor.h"
#include "Controls.h"

namespace drumit::ui
{

// Спектр до и после обработки и кривая тона с точками ручек.
// Всё считается в потоке окна и только пока панель открыта.
class Graphs final : public juce::Component
{
public:
    explicit Graphs (Processor&);
    ~Graphs() override;

    // точки для ручек режима; индекс - номер ручки
    void setNodes (std::vector<std::pair<int, std::unique_ptr<Node>>>);
    void setHot (int macro);
    void update (float seconds);
    void paint (juce::Graphics&) override;

private:
    void listen();
    void updateSpectrum (float seconds);
    void updateTone();

    static constexpr int points = 217, toneSteps = 401;

    Processor& processor;
    double rate = 0.0;
    int latency = 0;

    // история входа и выхода
    std::vector<float> input, output;
    juce::int64 written = 0;
    size_t mask = 0;

    std::unique_ptr<juce::dsp::FFT> transform;
    std::vector<float> window, spectrum;

    struct Curve
    {
        std::array<float, points> db;
        float hold = 0.0f; // сколько ещё держать форму удара, с
        Curve() { db.fill (-120.0f); }
    };
    Curve before, after;
    float loudest = -30.0f; // верх графика, медленно следует за дорожкой
    bool heard = false;

    Settings settings;
    float toneHz = -1.0f;
    std::array<float, toneSteps> tone {};
    std::vector<std::pair<int, std::unique_ptr<Node>>> nodes;
    std::vector<juce::Point<float>> places; // точка каждой ручки
    int hot = -1;
};

} // namespace drumit::ui
