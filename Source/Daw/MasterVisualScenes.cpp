#include "MasterVisualScenes.h"

namespace studio::masterVisuals
{
namespace
{
const juce::Colour tide(0xff70e9cf), sea(0xff59a4ff), violet(0xffa98ef2), amber(0xffffba73);
constexpr auto tau = juce::MathConstants<float>::twoPi;

float meter(float amplitude)
{
    if (amplitude < .001f) return 0.f;
    return std::clamp((20.f * std::log10(amplitude) + 60.f) / 60.f, 0.f, 1.f);
}

void outline(juce::Graphics& g, const juce::Path& path, juce::Colour tint, float width)
{
    g.setColour(tint);
    g.strokePath(path, juce::PathStrokeType(width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

template<size_t Size>
juce::Path polygon(const std::array<juce::Point<float>, Size>& points)
{
    juce::Path path;
    path.startNewSubPath(points.front());
    for (size_t i = 1; i < points.size(); ++i) path.lineTo(points[i]);
    path.closeSubPath();
    return path;
}
}

Frame read(const MasterSpectrum::Snapshot& signal, const MasterSpectrum::Trace* trace)
{
    if (!std::isfinite(signal.rate) || signal.rate <= 0) return {};

    Frame result;
    std::array<double, 2> power {};
    for (size_t window = 0; window < result.envelope.size(); ++window)
    {
        const auto first = window * MasterSpectrum::frames / result.envelope.size();
        const auto last = (window + 1) * MasterSpectrum::frames / result.envelope.size();
        float squared = 0;
        int count = 0;
        for (auto i = first; i < last; i += 4)
        {
            for (size_t channel = 0; channel < power.size(); ++channel)
            {
                const auto sample = signal.channels[channel][i];
                const auto square = std::isfinite(sample) ? std::min(1.f, std::abs(sample)) : 0.f;
                const auto energy = square * square;
                squared += energy;
                power[channel] += energy;
            }
            ++count;
        }
        result.envelope[window] = meter(std::sqrt(squared / (2 * count)));
        result.energy = std::max(result.energy, result.envelope[window]);
    }
    if (result.energy == 0) return {};

    const auto sum = power[0] + power[1];
    if (sum > 0) result.balance = static_cast<float>((power[1] - power[0]) / sum);
    const auto& env = result.envelope;
    const auto now = (env[20] + env[21] + env[22] + env[23]) * .25f;
    const auto before = (env[14] + env[15] + env[16] + env[17]) * .25f;
    result.accent = std::clamp(2.f * (now - before), 0.f, 1.f);

    if (trace)
        for (size_t sector = 0; sector < result.spectrum.size(); ++sector)
        {
            constexpr auto bins = MasterSpectrum::points / Frame::sectors;
            float peak = -72;
            for (size_t i = sector * bins; i < (sector + 1) * bins; ++i)
                if (const auto db = (*trace)[i]; std::isfinite(db)) peak = std::max(peak, db);
            result.spectrum[sector] = std::clamp((peak + 72) / 72, 0.f, 1.f);
        }
    return result;
}

void drawRibbons(juce::Graphics& g, juce::Rectangle<float> area, const Frame& frame)
{
    area.reduce(3.f, 4.f);
    if (area.getWidth() < 18 || area.getHeight() < 16) return;
    const auto width = area.getWidth(), height = area.getHeight(), centre = area.getCentreY();

    g.setColour(sea.withAlpha(.12f));
    for (int i = 0; i <= 8; ++i)
    {
        const auto x = area.getX() + width * i / 8;
        g.drawLine(x, centre - height * .33f, x, centre + height * .33f, .7f);
    }
    g.setColour(sea.withAlpha(.17f));
    g.drawLine(area.getX(), centre, area.getRight(), centre, .8f);

    constexpr size_t points = Frame::windows * 2 - 1;
    constexpr std::array frequencies {2, 6, 9};
    const std::array hues {violet, sea, tide};
    const auto firstX = area.getX() + width * .02f;
    const auto span = width * .96f;
    for (size_t strand = 0; strand < hues.size(); ++strand)
    {
        std::array<juce::Point<float>, points> top {}, bottom {};
        juce::Path ridge;
        const auto band = frame.spectrum[frequencies[strand]];
        const auto tint = hues[strand].interpolatedWith(amber, strand == 2 ? frame.accent * .64f : .08f * frame.accent);
        for (size_t i = 0; i < points; ++i)
        {
            const auto position = static_cast<float>(i) / (points - 1);
            const auto next = std::min(i / 2 + 1, frame.envelope.size() - 1);
            const auto envelope = (i % 2) == 0 ? frame.envelope[i / 2] : .5f * (frame.envelope[i / 2] + frame.envelope[next]);
            const auto edge = std::sin(juce::MathConstants<float>::pi * position);
            const auto roll = std::sin(tau * (position * (1.16f + .20f * strand) + .20f * strand)
                + 1.2f * frame.balance * envelope);
            const auto bend = std::sin(tau * (position * 2.3f + .16f * strand)) * .055f * band;
            const auto lane = .12f * (static_cast<float>(strand) - 1);
            const auto y = centre + height * (lane + edge * (roll * (.055f + .215f * envelope) + bend));
            const auto thickness = height * (.008f + edge * (.019f + .09f * band + .042f * frame.accent * position));
            const auto x = firstX + span * position;
            top[i] = {x, y - thickness};
            bottom[i] = {x, y + thickness};
            if (i == 0) ridge.startNewSubPath(top[i]);
            else ridge.lineTo(top[i]);
        }

        auto face = ridge;
        for (auto i = bottom.rbegin(); i != bottom.rend(); ++i) face.lineTo(*i);
        face.closeSubPath();
        juce::ColourGradient fill(tint.withAlpha(.025f), area.getX(), centre, tint.withAlpha(.035f), area.getRight(), centre, false);
        fill.addColour(.24, tint.withAlpha(.17f + .13f * frame.energy));
        fill.addColour(.63, tint.withAlpha(.24f + .29f * band));
        fill.addColour(.82, tint.withAlpha(.10f + .15f * frame.accent));
        g.setGradientFill(fill);
        g.fillPath(face);
        outline(g, ridge, tint.withAlpha(.23f + .55f * frame.energy), strand == 2 ? 1.4f : .9f);
    }
}

void drawPrism(juce::Graphics& g, juce::Rectangle<float> area, const Frame& frame)
{
    area.reduce(4.f, 4.f);
    if (area.getWidth() < 18 || area.getHeight() < 16) return;
    const auto origin = area.getCentre();
    const auto oy = area.getHeight() * .48f;
    const auto ox = std::min(area.getWidth() * .41f, oy * 2.15f);
    const auto point = [&](float number, float radius) {
        const auto angle = tau * number / Frame::sectors;
        return origin + juce::Point<float>(ox * std::sin(angle), -oy * std::cos(angle)) * radius;
    };

    std::array<juce::Point<float>, Frame::sectors> contour {}, inner {};
    for (size_t i = 0; i < contour.size(); ++i)
    {
        contour[i] = point(static_cast<float>(i), 1.f);
        inner[i] = point(static_cast<float>(i), .26f);
    }
    outline(g, polygon(contour), violet.withAlpha(.30f), .8f);
    outline(g, polygon(inner), sea.withAlpha(.28f), .8f);

    for (size_t i = 0; i < Frame::sectors; ++i)
    {
        const auto index = static_cast<float>(i);
        const auto level = frame.spectrum[i];
        const auto tip = .57f + .32f * level + .09f * frame.accent;
        const auto left = point(index, .53f), right = point(index + 1.f, .53f);
        const auto crown = point(index + .5f, tip);
        const auto base = point(index + .5f, .17f + .13f * level);
        const auto facet = point(index + .5f, .39f + .15f * level);
        const auto position = index / (Frame::sectors - 1);
        const auto hue = sea.interpolatedWith(violet, position)
            .interpolatedWith(amber, level * .30f + frame.accent * .32f);
        const auto light = .11f + .45f * level + .13f * frame.accent;

        const auto leftFace = polygon(std::array{base, left, crown, facet});
        g.setColour(hue.withAlpha(light));
        g.fillPath(leftFace);
        const auto rightFace = polygon(std::array{base, facet, crown, right});
        g.setColour(hue.interpolatedWith(tide, .32f).withAlpha(light * .56f));
        g.fillPath(rightFace);
        outline(g, polygon(std::array{base, left, crown, right}), hue.withAlpha(.25f + .46f * level), .8f);

        g.setColour(hue.withAlpha(.17f + .39f * level));
        g.drawLine({facet, crown}, .65f);
        g.drawLine({left, contour[i]}, .65f);
        if (level > .16f)
        {
            const auto size = 1.5f + 1.8f * level;
            g.fillEllipse(juce::Rectangle<float>(size, size).withCentre(crown));
        }
    }
    const auto core = juce::Rectangle<float>(std::min(4.0f + 5.0f * frame.accent, oy * .26f),
        std::min(4.0f + 5.0f * frame.accent, oy * .26f)).withCentre(origin);
    g.setColour(tide.interpolatedWith(amber, frame.accent).withAlpha(.38f + .5f * frame.energy));
    g.fillEllipse(core);
}
}
