#pragma once

#include "Folder.h"

namespace drumit
{

// Новые версии на GitHub: проверка, скачивание и замена файлов плагина. Один на все экземпляры в DAW.
// Бета видит и беты, и стабильные версии, стабильная - только стабильные.
class Updates final : private juce::Thread
{
public:
    enum class Stage { idle, checking, latest, found, downloading, installed, manual, failed };
    struct Release
    {
        juce::String version, page, archive, sha256;
    };
    struct Status
    {
        Stage stage = Stage::idle;
        Release release;
        float progress = 0.0f; // 0...1
        juce::String problem;  // по-английски
        juce::File file;       // manual: распакованный плагин
    };

    // address и bundle меняет только проверка без GitHub
    explicit Updates (juce::String address = "https://api.github.com/repos/iKonan-ru/drum-it/releases?per_page=20",
                      juce::File bundle = ownBundle());
    ~Updates() override;

    Status status() const;
    int change() const { return changes.load(); } // растёт при каждой смене состояния

    void checkIfDue(); // не чаще раза в сутки, без сообщений об ошибке
    void check();
    void install();
    void cancel();

    bool daily() const { return options.getBoolValue ("daily", true); }
    void setDaily (bool);
    // true - о найденной версии ещё не говорили; каждая называется сама только один раз
    bool announce();

    static bool isNewer (const juce::String& version, const juce::String& than);
    static juce::File ownBundle();
    juce::File installedAt() const { return bundle; }

private:
    void run() override;
    void start (Stage);
    void set (Status);
    void findRelease();
    void replacePlugin();
    bool fetch (const juce::String& from, juce::OutputStream& to, juce::int64 limit, std::function<void (float)> progress);

    const juce::String address;
    const juce::File bundle;
    juce::PropertiesFile options { settingsPlace (".updates") };
    juce::CriticalSection lock;
    Status now;
    std::atomic<int> changes { 0 };
    bool quiet = false;
    juce::WebInputStream* stream = nullptr;
};

} // namespace drumit
