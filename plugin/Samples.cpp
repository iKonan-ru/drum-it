#include "Samples.h"

namespace drumit
{

namespace
{
const juce::Identifier filesType { "FILES" }, slotType { "SLOT" }, nameKey { "name" }, fileKey { "file" },
    modeKey { "mode" }, indexKey { "index" }, markerKey { "marker_ms" }, polarityKey { "polarity" };
constexpr double roomTail = 1.0; // отзвук комнаты

juce::Identifier fileName (int number) { return "wav" + juce::String (number); }
} // namespace

Samples::Samples (Engine& e, const std::array<ModeValues, 9>& v, std::function<void()> c)
    : engine (e), values (v), changed (std::move (c)) {}

void Samples::prepare (double sampleRate)
{
    {
        const juce::ScopedLock scope (lock);
        rate = sampleRate;
    }
    render();
}

void Samples::render()
{
    const juce::ScopedLock scope (lock);
    if (rate <= 0.0)
        return;

    double seconds = 0.0;
    for (int mode = 1; mode <= 2; ++mode)
        for (int i = 0; i < LayerSettings::slots; ++i)
        {
            auto& p = place (mode, i);
            const float pitch = values[static_cast<size_t> (mode)].slots[static_cast<size_t> (i)].pitch->load();
            const bool same = p.doneFile == p.now.file && juce::exactlyEqual (p.doneMarker, p.now.markerMs)
                              && juce::exactlyEqual (p.donePitch, pitch) && juce::exactlyEqual (p.doneRate, rate);
            if (! same)
            {
                std::shared_ptr<Sound> sound;
                if (const auto& file = p.now.file)
                {
                    sound = std::make_shared<Sound> (renderSound (file->sound, p.now.markerMs * file->sound.rate / 1000.0, rate,
                                                                  static_cast<double> (pitch)));
                    mode == static_cast<int> (Mode::kick) ? findBody (*sound, 40.0, 200.0) : findBody (*sound, 120.0, 400.0);
                }
                // тот же файл с другой высотой или маркером: прежний выбор - лучшее начало
                const int side = std::exchange (p.stored, 0), known = p.doneFile == p.now.file ? polarity (mode, i) : side;
                p.seconds = sound == nullptr ? 0.0 : sound->length() / rate;
                p.doneFile = p.now.file;
                p.doneMarker = p.now.markerMs;
                p.donePitch = pitch;
                p.doneRate = rate;
                engine.layersOf (static_cast<Mode> (mode)).setSound (i, std::move (sound), known);
            }
            seconds = juce::jmax (seconds, p.seconds);
        }
    tail.store (roomTail + seconds);
}

Samples::Slot Samples::slot (int mode, int index) const
{
    const juce::ScopedLock scope (lock);
    return place (mode, index).now;
}

void Samples::set (int mode, int index, std::shared_ptr<const SampleFile> file)
{
    {
        const juce::ScopedLock scope (lock);
        auto& p = place (mode, index);
        p.before = p.now;
        // заполнение пустого слота отменять нечем: для этого есть удаление
        p.replaced = p.before.file != nullptr;
        p.now.markerMs = file == nullptr ? 0.0 : file->toMs (file->marker);
        p.now.file = std::move (file);
        ++edits;
    }
    changed();
}

void Samples::setMarker (int mode, int index, double ms)
{
    {
        const juce::ScopedLock scope (lock);
        auto& now = place (mode, index).now;
        if (now.file == nullptr)
            return;
        now.markerMs = juce::jlimit (0.0, now.file->toMs (now.file->sound.length() - 1), ms);
    }
    changed();
}

bool Samples::canUndo (int mode, int index) const
{
    const juce::ScopedLock scope (lock);
    return place (mode, index).replaced;
}

void Samples::undo (int mode, int index)
{
    {
        const juce::ScopedLock scope (lock);
        auto& p = place (mode, index);
        if (! p.replaced)
            return;
        p.now = std::exchange (p.before, {});
        p.replaced = false;
        ++edits;
    }
    changed();
}

void Samples::audition (int mode, int index) { engine.layersOf (static_cast<Mode> (mode)).audition (index); }

juce::ValueTree Samples::save (int only) const
{
    const juce::ScopedLock scope (lock);
    juce::ValueTree tree (treeType), files (filesType);
    std::vector<const juce::MemoryBlock*> stored; // одинаковые файлы хранятся один раз
    for (int mode = 1; mode <= 2; ++mode)
        for (int i = 0; i < LayerSettings::slots; ++i)
        {
            const auto& p = place (mode, i);
            const auto& now = p.now;
            if (now.file == nullptr || (only != 0 && only != mode))
                continue;
            const auto found = std::find_if (stored.begin(), stored.end(), [&] (const auto* bytes) { return *bytes == now.file->bytes; });
            const auto number = static_cast<int> (found - stored.begin());
            if (found == stored.end())
            {
                stored.push_back (&now.file->bytes);
                files.setProperty (fileName (number), juce::var (now.file->bytes), nullptr);
            }
            tree.appendChild ({ slotType, { { modeKey, mode }, { indexKey, i }, { nameKey, now.file->name },
                                            { fileKey, number }, { markerKey, now.markerMs },
                                            { polarityKey, p.stored != 0 ? p.stored : polarity (mode, i) } } }, nullptr);
        }
    tree.appendChild (files, nullptr);
    return tree;
}

void Samples::restore (const juce::ValueTree& tree, int only)
{
    decltype (places) loaded;
    const auto files = tree.getChildWithName (filesType);
    for (const auto& child : tree)
    {
        const int mode = child[modeKey], index = child[indexKey];
        if (! child.hasType (slotType) || mode < 1 || mode > 2 || index < 0 || index >= LayerSettings::slots)
            continue;
        const auto* bytes = files[fileName (child[fileKey])].getBinaryData();
        juce::String error;
        if (bytes == nullptr)
            continue;
        if (auto file = SampleFile::read (child[nameKey].toString(), *bytes, error))
        {
            auto& now = loaded[static_cast<size_t> (mode - 1)][static_cast<size_t> (index)].now;
            now.markerMs = juce::jlimit (0.0, file->toMs (file->sound.length() - 1), static_cast<double> (child[markerKey]));
            now.file = std::move (file);
            // пресет попадает на другую дорожку: там полярность ищется заново
            if (only == 0)
                loaded[static_cast<size_t> (mode - 1)][static_cast<size_t> (index)].stored = juce::jlimit (-1, 1, static_cast<int> (child[polarityKey]));
        }
    }
    {
        const juce::ScopedLock scope (lock);
        for (size_t m = 0; m < places.size(); ++m)
            for (size_t i = 0; i < places[m].size(); ++i)
            {
                if (only != 0 && static_cast<size_t> (only - 1) != m)
                    continue;
                places[m][i].now = loaded[m][i].now;
                places[m][i].stored = loaded[m][i].stored;
                places[m][i].before = {};
                places[m][i].replaced = false;
            }
        ++edits;
    }
    // сразу, а не в очередь: экспорт может начаться без окна
    render();
}

} // namespace drumit
