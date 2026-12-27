#include "Presets.h"

#include "Folder.h"

namespace drumit
{

namespace
{
constexpr auto suffix = ".drumit";
constexpr int formatVersion = 1;
const juce::Identifier presetType { "DrumITPreset" }, formatKey { "format" }, modeKey { "mode" };
} // namespace

Presets::Presets (juce::AudioProcessorValueTreeState& s, Samples& all, std::function<void (int)> done)
    : state (s), samples (all), loaded (std::move (done)) {}

juce::File Presets::folder (int mode) { return dataFolder().getChildFile ("Presets").getChildFile (modeNames()[mode - 1]); }

juce::File Presets::file (int mode, const juce::String& name) { return folder (mode).getChildFile (name + suffix); }

juce::Array<juce::File> Presets::list (int mode)
{
    auto files = folder (mode).findChildFiles (juce::File::findFiles, false, juce::String ("*") + suffix);
    std::sort (files.begin(), files.end(), [] (const auto& a, const auto& b) {
        return a.getFileName().compareNatural (b.getFileName()) < 0;
    });
    return files;
}

juce::String Presets::cleanName (const juce::String& name)
{
    // точка в начале прячет файл, точку и пробел в конце не принимает Windows
    return juce::File::createLegalFileName (name.trim()).substring (0, 60).trimCharactersAtStart (". ").trimCharactersAtEnd (". ");
}

std::vector<juce::RangedAudioParameter*> Presets::parametersOf (int mode) const
{
    const auto prefix = modeId (mode, "Amount").upToLastOccurrenceOf ("amount", false, false);
    std::vector<juce::RangedAudioParameter*> found;
    for (auto* each : state.processor.getParameters())
        if (auto* parameter = dynamic_cast<juce::RangedAudioParameter*> (each))
        {
            const auto& name = parameter->paramID;
            if (name.startsWith (prefix) || name == id::input || name == id::output || name == id::autoGain)
                found.push_back (parameter);
        }
    return found;
}

juce::String Presets::name (int mode) const
{
    const juce::ScopedLock scope (lock);
    return names[static_cast<size_t> (mode)];
}

void Presets::setName (int mode, const juce::String& name)
{
    const juce::ScopedLock scope (lock);
    names[static_cast<size_t> (mode)] = name;
}

juce::String Presets::save (int mode, const juce::String& name)
{
    juce::ValueTree tree (presetType);
    tree.setProperty (formatKey, formatVersion, nullptr);
    tree.setProperty (modeKey, modeNames()[mode - 1], nullptr);
    for (const auto* parameter : parametersOf (mode))
        tree.setProperty (parameter->paramID, parameter->convertFrom0to1 (parameter->getValue()), nullptr);
    if (hasLayers (mode))
        tree.appendChild (samples.save (mode), nullptr);

    juce::MemoryOutputStream bytes;
    tree.writeToStream (bytes);
    const auto target = file (mode, name);
    if (target.getParentDirectory().createDirectory().failed() || ! target.replaceWithData (bytes.getData(), bytes.getDataSize()))
        return "The file cannot be written to " + target.getParentDirectory().getFullPathName();
    setName (mode, name);
    return {};
}

juce::String Presets::load (const juce::File& source)
{
    // три сэмпла по 10 с занимают до 25 МБ
    juce::MemoryBlock bytes;
    if (source.getSize() > 64 * 1024 * 1024 || ! source.loadFileAsData (bytes))
        return "The file cannot be read.";

    // чужой файл не разбирать: у дерева в начале - его имя
    const auto type = presetType.toString().toStdString();
    juce::ValueTree tree;
    if (bytes.getSize() > type.size() && std::memcmp (bytes.getData(), type.c_str(), type.size() + 1) == 0)
        tree = juce::ValueTree::readFromData (bytes.getData(), bytes.getSize());
    const int mode = modeNames().indexOf (tree[modeKey].toString()) + 1;
    if (mode == 0)
        return "This is not a Drum/IT preset or the file is damaged.";
    if (static_cast<int> (tree[formatKey]) > formatVersion)
        return "The preset was made in a newer version of Drum/IT.";

    const auto set = [] (juce::RangedAudioParameter& parameter, float value) {
        if (juce::exactlyEqual (parameter.getValue(), value))
            return;
        parameter.beginChangeGesture();
        parameter.setValueNotifyingHost (value);
        parameter.endChangeGesture();
    };
    for (auto* parameter : parametersOf (mode))
    {
        // параметра ещё не было, когда сохраняли пресет, - исходное значение
        const auto* stored = tree.getPropertyPointer (parameter->paramID);
        const auto value = stored == nullptr ? 0.0f : static_cast<float> (*stored);
        const auto& range = parameter->getNormalisableRange();
        set (*parameter, stored == nullptr || ! std::isfinite (value)
                             ? parameter->getDefaultValue()
                             : parameter->convertTo0to1 (juce::jlimit (range.start, range.end, value)));
    }
    if (hasLayers (mode))
        samples.restore (tree.getChildWithName (Samples::treeType), mode);
    loaded (mode);
    setName (mode, source.getFileNameWithoutExtension());

    auto& choice = *state.getParameter (id::mode);
    set (choice, choice.convertTo0to1 (static_cast<float> (mode)));
    return {};
}

juce::String Presets::rename (int mode, const juce::File& source, const juce::String& name)
{
    const auto target = file (mode, name);
    // вторая проверка - смена только регистра букв: на Windows и macOS это тот же файл
    if (target.exists() && target != source)
        return "A preset with this name already exists.";
    if (! source.moveFileTo (target))
        return "The file cannot be renamed.";
    if (this->name (mode) == source.getFileNameWithoutExtension())
        setName (mode, name);
    return {};
}

juce::String Presets::remove (int mode, const juce::File& source)
{
    if (! source.moveToTrash())
        return "The file cannot be moved to the trash.";
    if (name (mode) == source.getFileNameWithoutExtension())
        setName (mode, {});
    return {};
}

void Presets::store (juce::ValueTree& project) const
{
    for (int mode = 1; mode <= modeNames().size(); ++mode)
        project.setProperty (modeId (mode, "Preset"), name (mode), nullptr);
}

void Presets::recall (const juce::ValueTree& project)
{
    for (int mode = 1; mode <= modeNames().size(); ++mode)
        setName (mode, project[juce::Identifier (modeId (mode, "Preset"))].toString());
}

} // namespace drumit
