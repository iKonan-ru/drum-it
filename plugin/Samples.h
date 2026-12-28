#pragma once

#include "Parameters.h"
#include "SampleFile.h"

namespace drumit
{

// Сэмплы Kick и Snare: файлы в слотах, отмена замены, пересчёт под высоту и частоту, хранение в проекте.
// Номер режима - 1 или 2. Не для аудиопотока.
class Samples
{
public:
    static inline const juce::Identifier treeType { "SAMPLES" };

    struct Slot
    {
        std::shared_ptr<const SampleFile> file;
        double markerMs = 0.0;
    };

    // changed - нужен пересчёт: вызвать render() в потоке интерфейса
    Samples (Engine&, const std::array<ModeValues, 5>&, std::function<void()> changed);

    void prepare (double sampleRate);
    void render();

    Slot slot (int mode, int index) const;
    void set (int mode, int index, std::shared_ptr<const SampleFile>); // пусто - удалить
    void setMarker (int mode, int index, double ms);
    bool canUndo (int mode, int index) const;
    void undo (int mode, int index);
    void audition (int mode, int index);
    // какой полярностью сэмпл складывается с живым ударом: 1, -1 или 0, если ударов ещё не было
    int polarity (int mode, int index) const { return engine.layersOf (static_cast<Mode> (mode)).polarity (index); }
    // растёт при каждой замене: окну пора перерисовать слоты
    int version() const { return edits.load(); }
    // хвост для DAW, секунды
    double longest() const { return tail.load(); }

    // only - один режим, 0 - оба
    juce::ValueTree save (int only = 0) const;
    void restore (const juce::ValueTree&, int only = 0);

private:
    struct Place
    {
        Slot now, before;
        bool replaced = false; // before - то, что было до последней замены
        // из чего сделан звук в проигрывателе
        std::shared_ptr<const SampleFile> doneFile;
        double doneMarker = 0.0, doneRate = 0.0, seconds = 0.0;
        float donePitch = 0.0f;
        int stored = 0; // полярность из проекта, ждёт пересчёта
    };
    Place& place (int mode, int index) { return places[static_cast<size_t> (mode - 1)][static_cast<size_t> (index)]; }
    const Place& place (int mode, int index) const { return places[static_cast<size_t> (mode - 1)][static_cast<size_t> (index)]; }

    Engine& engine;
    const std::array<ModeValues, 5>& values;
    std::function<void()> changed;
    juce::CriticalSection lock;
    std::array<std::array<Place, LayerSettings::slots>, 2> places;
    double rate = 0.0;
    std::atomic<int> edits { 0 };
    std::atomic<double> tail { 1.0 };
};

} // namespace drumit
