#include "Layers.h"

#include <algorithm>
#include <cmath>

namespace drumit
{

namespace
{
constexpr int voicesPerSlot = 8;

// плавные начало и конец затухания
float smooth (float x) { return x * x * (3.0f - 2.0f * x); }
float toGain (float db) { return db <= LayerSettings::silentDb ? 0.0f : std::pow (10.0f, db / 20.0f); }
} // namespace

void Layers::prepare (double sampleRate)
{
    rate = sampleRate;
    fadeLength = std::max (1, static_cast<int> (sampleRate * 0.002));
    for (auto& slot : list)
    {
        slot.gain.prepare (sampleRate);
        slot.audible.prepare (sampleRate);
    }
    reset();
}

void Layers::reset()
{
    for (auto& voice : voices)
        voice.sound = nullptr;
    active = 0;
    for (auto& flag : wantsAudition)
        flag.store (false);
}

void Layers::setSound (int index, std::shared_ptr<const Sound> sound, int polarity)
{
    const std::lock_guard lock (editing);
    auto& slot = list[static_cast<size_t> (index)];

    // последнюю запись аудиопоток уже принял и прежних голосов нет - старые звуки можно освободить
    if (slot.settled.load (std::memory_order_acquire) == slot.count && slot.entries.size() > 1)
        slot.entries.erase (slot.entries.begin(), slot.entries.end() - 1);

    slot.entries.push_back (std::make_unique<Entry> (Entry { std::move (sound), ++slot.count, polarity }));
    sides[static_cast<size_t> (index)].store (polarity);
    slot.wanted.store (slot.entries.back().get(), std::memory_order_release);
}

void Layers::update (const LayerSettings& settings, float ownGain, bool snap)
{
    const bool anySolo = std::any_of (settings.slot.begin(), settings.slot.end(), [] (const auto& s) { return s.solo && ! s.mute; });

    for (size_t i = 0; i < list.size(); ++i)
    {
        auto& slot = list[i];
        const auto& wanted = settings.slot[i];

        if (const auto* entry = slot.wanted.load (std::memory_order_acquire); entry != slot.current)
        {
            slot.current = entry;
            // прежний выбор весит как один уверенный удар
            slot.side = static_cast<float> (entry->polarity);
            slot.votes = std::abs (slot.side);
            sides[i].store (entry->polarity, std::memory_order_relaxed);
            for (auto& voice : voices)
                if (voice.sound != nullptr && voice.slot == static_cast<int> (i))
                    fadeOut (voice);
        }
        if (slot.current != nullptr && slot.settled.load (std::memory_order_relaxed) != slot.current->number
            && std::none_of (voices.begin(), voices.end(), [&] (const Voice& v) {
                   return v.sound != nullptr && v.slot == static_cast<int> (i) && v.sound != slot.current->sound.get();
               }))
            slot.settled.store (slot.current->number, std::memory_order_release);

        // смена полярности плавно проходит через тишину
        const float gain = toGain (settings.levelDb) * toGain (wanted.levelDb) * (wanted.invert ? -1.0f : 1.0f);
        const float audible = wanted.mute || (anySolo && ! wanted.solo) ? 0.0f : 1.0f;
        snap ? slot.gain.snap (gain) : slot.gain.set (gain);
        snap ? slot.audible.snap (audible) : slot.audible.set (audible);
        slot.offset = static_cast<int> (std::lround (rate * static_cast<double> (wanted.offsetMs) / 1000.0));

        if (wantsAudition[i].exchange (false))
            start (static_cast<int> (i), 0, ownGain, true);
    }
}

void Layers::fadeOut (Voice& voice) const
{
    if (voice.fadeOutLeft < 0)
        voice.fadeOutLeft = fadeLength;
}

float Layers::loudness (const Voice& voice)
{
    float peak = 0.0f;
    const auto& audio = voice.sound->audio[0];
    for (int i = voice.at; i < std::min (voice.at + 64, voice.sound->length()); ++i)
        peak = std::max (peak, std::abs (audio[static_cast<size_t> (i)]));
    return peak * std::abs (voice.gain);
}

void Layers::start (int index, int untilMarker, float gain, bool alone)
{
    const auto& slot = list[static_cast<size_t> (index)];
    if (slot.current == nullptr || slot.current->sound == nullptr || slot.current->sound->length() == 0)
        return;

    // свыше 8 голосов убирается самый тихий
    int count = 0;
    Voice* quietest = nullptr;
    Voice* place = nullptr;
    float least = 0.0f;
    for (auto& voice : voices)
    {
        if (voice.sound == nullptr)
            place = &voice;
        else if (voice.slot == index && voice.fadeOutLeft < 0)
        {
            ++count;
            const float loud = loudness (voice);
            if (quietest == nullptr || loud < least)
            {
                quietest = &voice;
                least = loud;
            }
        }
    }
    if (count >= voicesPerSlot)
        fadeOut (*quietest);
    if (place == nullptr)
        return;

    Voice voice;
    voice.sound = slot.current->sound.get();
    voice.slot = index;
    // полярность меняется только с новым ударом
    voice.gain = ! alone && polarity (index) < 0 ? -gain : gain;
    voice.alone = alone;
    voice.at = voice.sound->marker - untilMarker;
    if (voice.at < 0)
        voice.wait = std::exchange (voice.at, 0) * -1;
    else if (voice.at > 0)
        // звук начинается не с начала файла: короткий вход вместо щелчка
        voice.fadeIn = voice.fadeInLeft = std::clamp (untilMarker, 8, std::max (8, fadeLength / 2));
    if (voice.at >= voice.sound->length())
        return;

    *place = voice;
    ++active;
    played[static_cast<size_t> (index)].fetch_add (1, std::memory_order_relaxed);
}

void Layers::trigger (int untilMarker, float gain)
{
    for (int i = 0; i < slots; ++i)
    {
        const auto& slot = list[static_cast<size_t> (i)];
        // заглушённый слот молчит и лампой не мигает
        if (slot.audible.value() > 0.0f || slot.audible.moving())
            start (i, untilMarker + slot.offset, gain, false);
    }
}

// Сэмпл и живой удар складываются, когда их низ движется в одну сторону. Первый похожий удар выбирает
// полярность, а сменить её может только почти единогласный перевес многих ударов: иначе звук менялся бы на ходу.
void Layers::compare (Voice& voice, const float* live, int channels)
{
    const auto& body = voice.sound->body;
    const int at = voice.at - voice.sound->marker, length = static_cast<int> (body.size());
    if (voice.alone || at < 0 || at >= length)
        return;

    const float x = channels == 1 ? live[0] : 0.5f * (live[0] + live[1]);
    voice.match += x * body[static_cast<size_t> (at)];
    voice.liveEnergy += x * x;
    if (at + 1 < length || voice.liveEnergy <= 1.0e-9f)
        return;

    auto& slot = list[static_cast<size_t> (voice.slot)];
    if (slot.current == nullptr || slot.current->sound.get() != voice.sound)
        return;
    const float vote = voice.match / std::sqrt (voice.liveEnergy);
    slot.side = 0.85f * slot.side + vote;
    slot.votes = 0.85f * slot.votes + std::abs (vote);
    const int found = slot.side < 0.0f ? -1 : 1, chosen = polarity (voice.slot);
    const bool sure = chosen == 0 ? std::abs (slot.side) > 0.5f * slot.votes
                                  : std::abs (slot.side) > 0.8f * slot.votes && slot.votes > 1.0f;
    if (sure && found != chosen)
        sides[static_cast<size_t> (voice.slot)].store (found, std::memory_order_relaxed);
}

bool Layers::process (float* sum, const float* live, int channels)
{
    std::array<float, slots> gains {}, plain {};
    for (size_t i = 0; i < list.size(); ++i)
    {
        plain[i] = list[i].gain.next();
        gains[i] = plain[i] * list[i].audible.next();
    }
    if (active == 0)
        return false;

    for (auto& voice : voices)
    {
        if (voice.sound == nullptr)
            continue;
        if (voice.wait > 0)
        {
            --voice.wait;
            continue;
        }

        compare (voice, live, channels);
        const auto slot = static_cast<size_t> (voice.slot);
        float gain = voice.gain * (voice.alone ? plain[slot] : gains[slot]);
        if (voice.fadeInLeft > 0)
            gain *= smooth (1.0f - static_cast<float> (voice.fadeInLeft--) / static_cast<float> (voice.fadeIn));
        if (voice.fadeOutLeft >= 0)
            gain *= smooth (static_cast<float> (voice.fadeOutLeft--) / static_cast<float> (fadeLength));

        const auto at = static_cast<size_t> (voice.at);
        const float left = voice.sound->audio[0][at], right = voice.sound->channels > 1 ? voice.sound->audio[1][at] : left;
        if (channels == 1)
            sum[0] += 0.5f * (left + right) * gain;
        else
        {
            sum[0] += left * gain;
            sum[1] += right * gain;
        }

        if (++voice.at >= voice.sound->length() || voice.fadeOutLeft == 0)
        {
            voice.sound = nullptr;
            --active;
        }
    }
    return true;
}

} // namespace drumit
