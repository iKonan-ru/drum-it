#pragma once

#include "Samples.h"

namespace drumit
{

// Пресеты пользователя: один файл - один режим со всеми ручками, Input, Output, Auto Gain и сэмплами.
// Файлы разложены по папкам режимов. Не для аудиопотока; ошибки - по-английски, пусто - всё получилось.
class Presets
{
public:
    // loaded - режим загружен: сбросить то, что в пресет не входит
    Presets (juce::AudioProcessorValueTreeState&, Samples&, std::function<void (int mode)> loaded);

    static juce::File folder (int mode);
    static juce::File file (int mode, const juce::String& name);
    static juce::Array<juce::File> list (int mode); // по алфавиту
    // имя без знаков, которых не бывает в именах файлов
    static juce::String cleanName (const juce::String&);

    // последний загруженный или сохранённый пресет режима, хранится в проекте
    juce::String name (int mode) const;

    juce::String save (int mode, const juce::String& name);
    juce::String load (const juce::File&);
    juce::String rename (int mode, const juce::File&, const juce::String& name);
    juce::String remove (int mode, const juce::File&); // в корзину системы

    void store (juce::ValueTree& project) const;
    void recall (const juce::ValueTree& project);

private:
    std::vector<juce::RangedAudioParameter*> parametersOf (int mode) const;
    void setName (int mode, const juce::String&);

    juce::AudioProcessorValueTreeState& state;
    Samples& samples;
    std::function<void (int)> loaded;
    juce::CriticalSection lock;
    std::array<juce::String, 5> names;
};

} // namespace drumit
