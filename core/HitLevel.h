#pragma once

namespace drumit
{

// Обычная громкость ударов на дорожке. По ней обработка приводит звук к одному уровню и возвращает
// обратно: ручки одинаково работают на тихой и громкой записи.
class HitLevel
{
public:
    // пик обычного удара внутри обработки, dBFS
    static constexpr float reference = -8.0f;

    void prepare (double sampleRate);
    // скачок транспорта: недослушанный удар забывается, найденное остаётся
    void reset();
    // значение из проекта; 0 - ещё не найдено
    void restore (float peakDb);

    // peak - вход до ручки Input
    void process (float peak, bool onset);
    float foundDb() const { return found; }
    // сколько прибавить до reference, дБ
    float gainDb() const;
    // начался удар намного громче найденного
    bool urgent() const { return jumping; }

private:
    void finishHit();
    void setFound (float db);

    double rate = 0.0;
    float found = 0.0f, surprise = 0.0f; // громче surprise - явно другой материал
    float loudest = 0.0f;
    int left = 0;                        // отсчётов до конца замера удара
    int sinceHit = 0, interval = 0;
    int hits = 0;
    bool jumping = false;
};

} // namespace drumit
