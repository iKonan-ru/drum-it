#pragma once

#include <juce_data_structures/juce_data_structures.h>

namespace drumit
{

// Настройки окна, пресеты и обновления лежат рядом: Miligany в папке данных пользователя
inline juce::PropertiesFile::Options settingsPlace (const char* suffix)
{
    juce::PropertiesFile::Options place;
    place.applicationName = "DrumIT";
    place.folderName = "Miligany";
    place.filenameSuffix = suffix;
    place.osxLibrarySubFolder = "Application Support";
    return place;
}

inline juce::File dataFolder() { return settingsPlace (".settings").getDefaultFile().getSiblingFile ("DrumIT"); }

} // namespace drumit
