#pragma once

#include <juce_dsp/juce_dsp.h>

#include "../Processor.h"
#include "Controls.h"

namespace drumit::ui
{

// Слева последний удар до и после обработки, справа спектр входа и кривая тона с точками ручек.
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
    void startHit();
    void capture();
    void advanceHit (float seconds);
    void updateSpectrum (float seconds);
    void updateTone();

    static constexpr int columns = 856, points = 97, toneSteps = 201;
    static constexpr double shownMs = 260.0;

    Processor& processor;
    double rate = 0.0;
    int latency = 0;
    OnsetDetector onsets;

    // история входа и выхода
    std::vector<float> input, output;
    juce::int64 written = 0, hitAt = -1;
    size_t mask = 0;

    struct Span
    {
        float low = 0.0f, high = 0.0f;
    };
    struct Hit
    {
        std::array<Span, columns> before {}, after {};
        float peak = 0.0f;
    };
    // новый удар рисуется слева направо, пока звучит, поверх прошлого
    Hit fresh, past;
    size_t captured = 0;        // готовых столбцов нового удара
    float drawn = 0.0f;         // сколько из них уже показано
    float shownPeak = 0.0f;     // масштаб нового удара, меняется плавно
    float sinceStart = 0.0f;    // секунды
    bool hasHit = false, moving = false;

    std::unique_ptr<juce::dsp::FFT> transform;
    std::vector<float> window, spectrum;
    std::array<float, points> levels;
    bool heard = false;

    Settings settings;
    float toneHz = -1.0f;
    std::array<float, toneSteps> tone {};
    std::vector<std::pair<int, std::unique_ptr<Node>>> nodes;
    std::vector<juce::Point<float>> places; // точка каждой ручки
    int hot = -1;
};

} // namespace drumit::ui
