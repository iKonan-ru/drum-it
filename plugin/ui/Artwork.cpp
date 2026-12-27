#include "Artwork.h"

#include <BinaryData.h>

namespace drumit::ui
{

namespace
{
// уменьшение со средним по площади: билинейное при таком сжатии даёт рябь на шлифовке
juce::Image shrink (const juce::Image& source, int width, int height)
{
    struct Part
    {
        int first;
        std::vector<float> weight;
    };
    const auto split = [] (int from, int to) {
        std::vector<Part> parts (static_cast<size_t> (to));
        const double step = static_cast<double> (from) / to;
        for (int i = 0; i < to; ++i)
        {
            const double a = i * step, b = juce::jmin (static_cast<double> (from), a + step);
            auto& part = parts[static_cast<size_t> (i)];
            part.first = static_cast<int> (a);
            for (int k = part.first; k < b && k < from; ++k)
                part.weight.push_back (static_cast<float> ((juce::jmin (b, k + 1.0) - juce::jmax (a, static_cast<double> (k))) / (b - a)));
        }
        return parts;
    };
    const auto columns = split (source.getWidth(), width), lines = split (source.getHeight(), height);

    juce::Image result (juce::Image::RGB, width, height, false, juce::SoftwareImageType());
    const juce::Image::BitmapData in (source, juce::Image::BitmapData::readOnly);
    juce::Image::BitmapData out (result, juce::Image::BitmapData::writeOnly);

    std::vector<float> sum (static_cast<size_t> (width) * 3);
    for (int y = 0; y < height; ++y)
    {
        std::fill (sum.begin(), sum.end(), 0.0f);
        const auto& line = lines[static_cast<size_t> (y)];
        for (size_t k = 0; k < line.weight.size(); ++k)
        {
            const auto* row = in.getLinePointer (line.first + static_cast<int> (k));
            for (size_t x = 0; x < columns.size(); ++x)
            {
                const auto* pixel = row + columns[x].first * in.pixelStride;
                for (const float weight : columns[x].weight)
                {
                    for (size_t c = 0; c < 3; ++c)
                        sum[x * 3 + c] += pixel[c] * weight * line.weight[k];
                    pixel += in.pixelStride;
                }
            }
        }
        auto* to = out.getLinePointer (y);
        for (size_t x = 0; x < columns.size(); ++x, to += out.pixelStride)
            for (size_t c = 0; c < 3; ++c)
                to[c] = static_cast<juce::uint8> (sum[x * 3 + c] + 0.5f);
    }
    return result;
}

juce::Image picture (const void* data, int size, float scale)
{
    const auto source = juce::SoftwareImageType().convert (juce::ImageFileFormat::loadFrom (data, static_cast<size_t> (size)));
    const int width = juce::roundToInt (Artwork::width * scale), height = juce::roundToInt (Artwork::height * scale);
    const bool exact = source.getWidth() == width && source.getHeight() == height;
    // картинка системы рисуется быстрее: её не нужно передавать заново при каждой перерисовке
    return juce::NativeImageType().convert (exact ? source : shrink (source, width, height));
}
} // namespace

void Artwork::load (float scale)
{
    scale = juce::jlimit (0.5f, 4.0f, scale);
    if (juce::exactlyEqual (scale, loaded))
        return;

    loaded = scale;
    const bool large = scale > 2.0f;
    body = large ? picture (BinaryData::body4_jpg, BinaryData::body4_jpgSize, scale)
                 : picture (BinaryData::body2_jpg, BinaryData::body2_jpgSize, scale);
    plain = large ? picture (BinaryData::plain4_jpg, BinaryData::plain4_jpgSize, scale)
                  : picture (BinaryData::plain2_jpg, BinaryData::plain2_jpgSize, scale);
}

// ---------------------------------------------------------------------------------------------

Metal::Metal()
{
    // профили сняты с рендера корпуса: 512 направлений, RGB
    constexpr int measured = 512;
    const auto* data = reinterpret_cast<const juce::uint8*> (BinaryData::light_bin);
    const int profiles = BinaryData::light_binSize / (measured * 3);
    lights.reserve (static_cast<size_t> (profiles * around * 3));
    for (int p = 0; p < profiles; ++p)
        for (int i = 0; i < around; ++i)
        {
            const int step = around / measured, a = i / step, b = (a + 1) % measured;
            const float part = static_cast<float> (i % step) / static_cast<float> (step);
            for (int c = 0; c < 3; ++c)
                lights.push_back (static_cast<float> (data[(p * measured + a) * 3 + c]) * (1.0f - part)
                                  + static_cast<float> (data[(p * measured + b) * 3 + c]) * part);
        }

    // риски: каждая строка - кольцо со своими дугами
    juce::Random random (7);
    const auto wave = [&] (int knots) {
        std::vector<float> knot (static_cast<size_t> (knots)), out (around);
        for (auto& k : knot)
            k = random.nextFloat() * 2.0f - 1.0f;
        for (int t = 0; t < around; ++t)
        {
            const float at = static_cast<float> (t) / around * static_cast<float> (knots);
            const int i = static_cast<int> (at);
            const float f = at - static_cast<float> (i), u = f * f * (3.0f - 2.0f * f);
            out[static_cast<size_t> (t)] = knot[static_cast<size_t> (i)] * (1.0f - u) + knot[static_cast<size_t> ((i + 1) % knots)] * u;
        }
        return out;
    };

    shift.resize (static_cast<size_t> (rows * around));
    grit.resize (shift.size());
    for (int r = 0; r < rows; ++r)
    {
        const auto wide = wave (5 + random.nextInt (7)), narrow = wave (18 + random.nextInt (30));
        const float base = (random.nextFloat() * 2.0f - 1.0f) * 0.03f;
        const auto row = static_cast<size_t> (r * around);
        for (size_t t = 0; t < around; ++t)
        {
            shift[row + t] = juce::roundToInt (wide[t] * 24.0f + narrow[t] * 11.0f);
            grit[row + t] = 1.0f + base + wide[t] * 0.055f + narrow[t] * 0.05f;
        }
        if (random.nextFloat() < 0.34f) // отдельная заметная царапина
        {
            const int start = random.nextInt (around), length = juce::roundToInt (around * (0.05f + random.nextFloat() * 0.2f));
            const float depth = (random.nextFloat() < 0.62f ? -1.0f : 1.0f) * (0.10f + random.nextFloat() * 0.13f);
            for (int i = 0; i < length; ++i)
                grit[row + static_cast<size_t> ((start + i) % around)]
                    += depth * juce::jmin (1.0f, static_cast<float> (juce::jmin (i, length - i)) / 40.0f);
        }
    }
    for (int t = 0; t < around; ++t)
    {
        const float a = static_cast<float> (t) / around * juce::MathConstants<float>::twoPi;
        warp.push_back (juce::roundToInt (7.0f * std::sin (2.0f * a + 1.0f) + 6.0f * std::sin (3.0f * a + 4.0f)
                                          + 4.0f * std::sin (7.0f * a + 2.0f)));
    }
}

void Metal::draw (juce::Image& image, juce::Point<float> centre, float radius, float scale, int light, float turn) const
{
    juce::Image::BitmapData pixels (image, juce::Image::BitmapData::readWrite);
    const auto* profile = lights.data() + light * around * 3;
    constexpr int mask = around - 1;
    constexpr float perRadian = around / juce::MathConstants<float>::twoPi;
    const int turned = juce::roundToInt (turn * perRadian);

    const int top = juce::jmax (0, static_cast<int> (centre.y - radius - 1.0f)),
              bottom = juce::jmin (image.getHeight() - 1, static_cast<int> (centre.y + radius + 1.0f)),
              left = juce::jmax (0, static_cast<int> (centre.x - radius - 1.0f)),
              right = juce::jmin (image.getWidth() - 1, static_cast<int> (centre.x + radius + 1.0f));

    for (int y = top; y <= bottom; ++y)
    {
        auto* pixel = reinterpret_cast<juce::PixelARGB*> (pixels.getPixelPointer (left, y));
        const float v = static_cast<float> (y) + 0.5f - centre.y;
        for (int x = left; x <= right; ++x, ++pixel)
        {
            const float u = static_cast<float> (x) + 0.5f - centre.x, distance = std::sqrt (u * u + v * v);
            const float cover = juce::jlimit (0.0f, 1.0f, radius - distance + 0.5f);
            if (cover <= 0.0f)
                continue;

            const auto row = static_cast<size_t> (juce::jmin (rows - 1, static_cast<int> (distance / scale * 2.8f)) * around);
            const int angle = juce::roundToInt (std::atan2 (u, -v) * perRadian);
            const auto own = static_cast<size_t> ((angle - turned) & mask); // место на самой ручке
            const auto* lit = profile + ((angle + shift[row + own] + warp[own]) & mask) * 3;
            const float bright = grit[row + own];
            const auto level = [&] (int c) { return static_cast<juce::uint8> (juce::jmin (255.0f, lit[c] * bright)); };

            juce::PixelARGB metal (255, level (0), level (1), level (2));
            metal.multiplyAlpha (cover);
            pixel->blend (metal);
        }
    }
}

} // namespace drumit::ui
