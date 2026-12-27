#include "Updates.h"

#include <juce_cryptography/juce_cryptography.h>

#if JUCE_WINDOWS
 #define NOMINMAX
 #include <windows.h>
 #include <objbase.h>
 #include <shellapi.h>
#elif JUCE_MAC
 #include <sys/xattr.h>
#endif

namespace drumit
{

namespace
{
#if JUCE_WINDOWS
constexpr auto archiveName = "DrumIT-Windows.zip";
#elif JUCE_MAC
constexpr auto archiveName = "DrumIT-macOS.zip";
#else
constexpr auto archiveName = "DrumIT-Linux.zip"; // не выпускается
#endif
constexpr auto bundleName = "DrumIT.vst3";
constexpr juce::int64 day = 24 * 60 * 60 * 1000;

// X.Y.Z или X.Y.Z-beta.N; стабильная новее своих бет
std::array<int, 4> rank (const juce::String& version)
{
    const auto numbers = juce::StringArray::fromTokens (version.upToFirstOccurrenceOf ("-", false, false), ".", "");
    if (numbers.size() != 3)
        return {};
    const auto beta = version.fromFirstOccurrenceOf ("-beta.", false, false);
    return { numbers[0].getIntValue(), numbers[1].getIntValue(), numbers[2].getIntValue(),
             beta.isEmpty() ? std::numeric_limits<int>::max() : beta.getIntValue() };
}

bool isBeta (const juce::String& version) { return version.contains ("-"); }

// Загруженный в DAW файл нельзя стереть или переписать, но можно переименовать. Поэтому прежние файлы
// уходят в aside, новые встают на их место; не вышло - всё возвращается.
bool swapFiles (const juce::File& bundle, const juce::File& fresh, const juce::File& aside)
{
    std::vector<std::pair<juce::File, juce::File>> moved;
    const auto moveAll = [&] (const juce::File& from, const juce::File& to) {
        for (const auto& file : from.findChildFiles (juce::File::findFiles, true))
        {
            const auto target = to.getChildFile (file.getRelativePathFrom (from));
            if (target.getParentDirectory().createDirectory().failed() || ! file.moveFileTo (target))
                return false;
            moved.emplace_back (file, target);
        }
        return true;
    };
    if (moveAll (bundle, aside) && moveAll (fresh, bundle))
    {
        bundle.setLastModificationTime (juce::Time::getCurrentTime()); // чтобы DAW заметила замену
        return true;
    }
    for (auto each = moved.rbegin(); each != moved.rend(); ++each)
        each->second.moveFileTo (each->first);
    return false;
}

// Program Files закрыта для записи: один раз спросить разрешение на папку самого плагина
bool allowWriting ([[maybe_unused]] const juce::File& bundle, [[maybe_unused]] const std::function<bool()>& stop)
{
   #if JUCE_WINDOWS
    const auto user = juce::SystemStats::getEnvironmentVariable ("USERDOMAIN", ".") + "\\" + juce::SystemStats::getLogonName();
    const auto tool = juce::File::getSpecialLocation (juce::File::windowsSystemDirectory).getChildFile ("icacls.exe").getFullPathName();
    const auto arguments = "\"" + bundle.getFullPathName() + "\" /grant \"" + user + ":(OI)(CI)M\" /T";

    const bool com = SUCCEEDED (CoInitializeEx (nullptr, COINIT_APARTMENTTHREADED));
    SHELLEXECUTEINFOW info {};
    info.cbSize = sizeof (info);
    info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
    info.lpVerb = L"runas";
    info.lpFile = tool.toWideCharPointer();
    info.lpParameters = arguments.toWideCharPointer();
    info.nShow = SW_HIDE;
    DWORD code = 1;
    if (ShellExecuteExW (&info) && info.hProcess != nullptr)
    {
        for (int i = 0; i < 300 && ! stop() && WaitForSingleObject (info.hProcess, 100) == WAIT_TIMEOUT; ++i) {}
        GetExitCodeProcess (info.hProcess, &code);
        CloseHandle (info.hProcess);
    }
    if (com)
        CoUninitialize();
    return code == 0;
   #else
    return false;
   #endif
}
} // namespace

juce::File Updates::ownBundle()
{
    // DrumIT.vst3/Contents/<система>/DrumIT
    const auto folder = juce::File::getSpecialLocation (juce::File::currentExecutableFile)
                            .getParentDirectory().getParentDirectory().getParentDirectory();
    return folder.hasFileExtension (".vst3") ? folder : juce::File();
}

bool Updates::isNewer (const juce::String& version, const juce::String& than) { return rank (version) > rank (than); }

Updates::Updates (juce::String from, juce::File own) : Thread ("DrumIT updates"), address (std::move (from)), bundle (std::move (own))
{
    // найденное вчера показывается сразу, без нового запроса
    const auto known = juce::JSON::parse (options.getValue ("release"));
    if (const auto version = known["version"].toString(); isNewer (version, DRUMIT_VERSION))
        now = { Stage::found, { version, known["page"], known["archive"], known["sha256"] }, 0.0f, {}, {} };
}

Updates::~Updates()
{
    cancel();
    stopThread (20000);
}

Updates::Status Updates::status() const
{
    const juce::ScopedLock scope (lock);
    return now;
}

void Updates::set (Status next)
{
    const juce::ScopedLock scope (lock);
    now = std::move (next);
    ++changes;
}

void Updates::setDaily (bool on)
{
    options.setValue ("daily", on);
    options.saveIfNeeded();
}

bool Updates::announce()
{
    const auto current = status();
    if (current.stage != Stage::found || options.getValue ("told") == current.release.version)
        return false;
    options.setValue ("told", current.release.version);
    options.saveIfNeeded();
    return true;
}

void Updates::checkIfDue()
{
    const auto passed = juce::Time::currentTimeMillis() - options.getValue ("checked").getLargeIntValue();
    if (! daily() || (passed >= 0 && passed < day))
        return;
    quiet = true;
    start (Stage::checking);
}

void Updates::check()
{
    quiet = false;
    start (Stage::checking);
}

void Updates::install() { start (Stage::downloading); }

void Updates::start (Stage stage)
{
    auto next = status();
    if (next.stage == Stage::checking || next.stage == Stage::downloading || next.stage == Stage::installed)
        return;
    stopThread (1000); // прежняя работа уже закончена, поток мог не успеть выйти
    next.stage = stage;
    next.progress = 0.0f;
    set (std::move (next));
    startThread();
}

void Updates::cancel()
{
    signalThreadShouldExit();
    const juce::ScopedLock scope (lock);
    if (stream != nullptr)
        stream->cancel();
}

void Updates::run()
{
    status().stage == Stage::checking ? findRelease() : replacePlugin();
}

bool Updates::fetch (const juce::String& from, juce::OutputStream& to, juce::int64 limit, std::function<void (float)> progress)
{
    juce::WebInputStream web (juce::URL (from), false);
    // без имени программы GitHub не отвечает; о пользователе не сообщается ничего
    web.withExtraHeaders ("User-Agent: DrumIT\r\nAccept: application/vnd.github+json, application/octet-stream")
        .withConnectionTimeout (10000);
    {
        const juce::ScopedLock scope (lock);
        stream = &web;
    }
    const juce::ScopeGuard done { [this] {
        const juce::ScopedLock scope (lock);
        stream = nullptr;
    } };

    if (threadShouldExit() || ! web.connect (nullptr) || web.getStatusCode() != 200)
        return false;
    const auto total = web.getTotalLength();
    juce::HeapBlock<char> part (32768);
    juce::int64 all = 0;
    while (! threadShouldExit())
    {
        const int count = web.read (part, 32768);
        if (count <= 0)
            return count == 0 && ! web.isError() && (total < 0 || all == total);
        all += count;
        if (all > limit || ! to.write (part, static_cast<size_t> (count)))
            return false;
        if (total > 0)
            progress (static_cast<float> (all) / static_cast<float> (total));
    }
    return false;
}

void Updates::findRelease()
{
    const auto before = status().release;
    juce::MemoryOutputStream text;
    const bool read = fetch (address, text, 8 * 1024 * 1024, [] (float) {});
    const auto answer = read ? juce::JSON::parse (text.toUTF8()) : juce::var();
    const auto* releases = answer.getArray();
    if (releases == nullptr)
    {
        // тихая проверка не мешает: нет сети - найденное раньше остаётся
        if (quiet || threadShouldExit())
            set ({ before.version.isEmpty() ? Stage::idle : Stage::found, before, 0.0f, {}, {} });
        else
            set ({ Stage::failed, before, 0.0f, "GitHub did not respond. Check the internet connection and try again.", {} });
        return;
    }

    Release best { DRUMIT_VERSION, {}, {}, {} };
    for (const auto& each : *releases)
    {
        const auto version = each["tag_name"].toString().trimCharactersAtStart ("v");
        if (each["draft"] || (isBeta (version) && ! isBeta (DRUMIT_VERSION)) || ! isNewer (version, best.version))
            continue;
        if (const auto* files = each["assets"].getArray())
            for (const auto& file : *files)
                if (file["name"] == archiveName && file["digest"].toString().startsWith ("sha256:"))
                    best = { version, each["html_url"], file["browser_download_url"], file["digest"].toString().substring (7) };
    }

    const bool found = best.archive.isNotEmpty();
    juce::DynamicObject::Ptr known = new juce::DynamicObject();
    known->setProperty ("version", found ? best.version : juce::String());
    known->setProperty ("page", best.page);
    known->setProperty ("archive", best.archive);
    known->setProperty ("sha256", best.sha256);
    options.setValue ("release", juce::JSON::toString (juce::var (known.get()), true));
    options.setValue ("checked", juce::String (juce::Time::currentTimeMillis()));
    options.saveIfNeeded();
    set ({ found ? Stage::found : Stage::latest, found ? best : Release(), 0.0f, {}, {} });
}

void Updates::replacePlugin()
{
    const auto release = status().release;
    const auto fail = [&] (const juce::String& problem) {
        // отмена возвращает к предложению обновиться
        set ({ threadShouldExit() ? Stage::found : Stage::failed, release, 0.0f, threadShouldExit() ? juce::String() : problem, {} });
    };

    // остатки прошлых обновлений: пока их держит DAW, они не удалятся, это не ошибка
    const auto all = dataFolder().getChildFile ("Update");
    all.deleteRecursively();
    const auto work = all.getChildFile (juce::String (juce::Time::currentTimeMillis()));
    const auto archive = work.getChildFile (archiveName), fresh = work.getChildFile (bundleName);
    if (work.createDirectory().failed())
        return fail ("The folder cannot be created: " + work.getFullPathName());

    {
        juce::FileOutputStream out (archive);
        int shown = 0;
        const bool ready = out.openedOk() && fetch (release.archive, out, 256 * 1024 * 1024, [&] (float part) {
            if (const int percent = juce::roundToInt (part * 100.0f); std::exchange (shown, percent) != percent)
                set ({ Stage::downloading, release, part, {}, {} });
        });
        if (! ready)
            return fail ("The download was interrupted. Check the internet connection and try again.");
    }
    if (juce::SHA256 (archive).toHexString() != release.sha256)
        return fail ("The downloaded file is damaged. Try again.");

    juce::ZipFile zip (archive);
    for (int i = 0; i < zip.getNumEntries(); ++i)
        if (zip.getEntry (i)->filename.startsWith (juce::String (bundleName) + "/"))
            if (const auto result = zip.uncompressEntry (i, work); result.failed())
                return fail ("The downloaded file cannot be unpacked.");

    // в архиве должна быть программа для этой же системы
    const auto programs = [] (const juce::File& where) {
        juce::StringArray names;
        for (const auto& file : where.getChildFile ("Contents").findChildFiles (juce::File::findFiles, true, "DrumIT*"))
            names.add (file.getRelativePathFrom (where));
        names.sort (false);
        return names;
    };
    if (programs (fresh).isEmpty() || (bundle != juce::File() && programs (fresh) != programs (bundle)))
        return fail ("The downloaded file does not fit this system.");
    for (const auto& file : fresh.findChildFiles (juce::File::findFiles, true))
    {
        if (file.getFileName().startsWith ("DrumIT"))
            file.setExecutePermission (true);
       #if JUCE_MAC
        // архив сверен с релизом; метка "скачано из интернета" не дала бы загрузить плагин
        removexattr (file.getFullPathName().toRawUTF8(), "com.apple.quarantine", 0);
       #endif
    }

    const auto aside = work.getChildFile ("old");
    if (bundle != juce::File()
        && (swapFiles (bundle, fresh, aside)
            || (allowWriting (bundle, [this] { return threadShouldExit(); }) && swapFiles (bundle, fresh, aside))))
    {
        archive.deleteFile();
        options.setValue ("release", {});
        options.saveIfNeeded();
        set ({ Stage::installed, release, 1.0f, {}, {} });
    }
    else
        set ({ Stage::manual, release, 1.0f, {}, fresh });
}

} // namespace drumit
