#include "MasterVisualizer.h"

namespace studio
{
float MasterVisualizer::frequencyPosition(int frequency)
{
    return std::log(frequency / 25.0f) / std::log(14000.0f / 25.0f);
}

juce::ColourGradient MasterVisualizer::spectrumColours(juce::Rectangle<int> area)
{
    juce::ColourGradient palette(orchid, static_cast<float>(area.getX()), 0,
        warm, static_cast<float>(area.getRight()), 0, false);
    palette.addColour(0.32, cool);
    palette.addColour(0.61, mint);
    palette.addColour(0.82, juce::Colour(0xffe4ed6a));
    return palette;
}

void MasterVisualizer::levelGrid(juce::Graphics& g, juce::Rectangle<int> area, const juce::Rectangle<int>& scale)
{
    for (int level = 0; level >= -90; level -= (area.getHeight() < 36 ? 45 : 30))
    {
        const auto y = juce::jlimit(area.getY() + 1, area.getBottom() - 1, juce::roundToInt(yAt(area, static_cast<float>(level), -90)));
        g.setColour(cool.withAlpha(level == 0 ? 0.30f : 0.16f));
        g.drawHorizontalLine(y, static_cast<float>(area.getX()), static_cast<float>(area.getRight()));
        caption(g, juce::String(level), scale.withHeight(12).withCentre({scale.getCentreX(), y}), secondary, 9);
    }
}

void MasterVisualizer::drawSpectrum(juce::Graphics& g, juce::Rectangle<int> area) const
{
    glass(g, area.toFloat(), cool);
    area.reduce(5, 6);
    auto axis = area.removeFromBottom(14);
    const auto scale = area.removeFromLeft(25);
    axis.removeFromLeft(25);
    levelGrid(g, area, scale);
    for (const auto freq : {50, 100, 200, 500, 1000, 2000, 5000, 10000})
    {
        const auto x = area.getX() + juce::roundToInt(frequencyPosition(freq) * area.getWidth());
        g.setColour(cool.withAlpha(freq == 100 || freq == 1000 || freq == 10000 ? 0.25f : 0.10f));
        g.drawVerticalLine(x, static_cast<float>(area.getY()), static_cast<float>(area.getBottom()));
        if (freq == 100 || freq == 1000 || freq == 10000)
            caption(g, freq == 100 ? "100" : freq == 1000 ? "1k" : "10k",
                axis.withSizeKeepingCentre(28, 12).withCentre({x, axis.getCentreY()}), cool, 10);
    }
    juce::Path outline;
    for (size_t i = 0; i < trace.size(); ++i)
    {
        const auto x = area.getX() + area.getWidth() * (static_cast<float>(i) / (trace.size() - 1));
        const auto y = yAt(area, trace[i], -90);
        if (i == 0) outline.startNewSubPath(x, y);
        else outline.lineTo(x, y);
    }
    auto fill = outline;
    fill.lineTo(static_cast<float>(area.getRight()), static_cast<float>(area.getBottom()));
    fill.lineTo(static_cast<float>(area.getX()), static_cast<float>(area.getBottom()));
    fill.closeSubPath();
    const auto palette = spectrumColours(area);
    auto wash = palette;
    wash.multiplyOpacity(0.18f);
    g.setGradientFill(wash);
    g.fillPath(fill);
    auto halo = palette;
    halo.multiplyOpacity(0.24f);
    g.setGradientFill(halo);
    g.strokePath(outline, juce::PathStrokeType(6.0f, juce::PathStrokeType::curved));
    g.setGradientFill(palette);
    g.strokePath(outline, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved));
}

juce::Colour MasterVisualizer::heat(float value)
{
    static const std::array palette {juce::Colour(0xff080b20), juce::Colour(0xff25216d),
        juce::Colour(0xff6542cb), juce::Colour(0xffc234ab), juce::Colour(0xffff6346),
        juce::Colour(0xffffc55e), juce::Colour(0xfffff0b1)};
    const auto position = std::pow(value, 0.75f) * (palette.size() - 1);
    const auto step = std::min(static_cast<size_t>(position), palette.size() - 2);
    return palette[step].interpolatedWith(palette[step + 1], position - static_cast<float>(step));
}

void MasterVisualizer::appendSpectrogram()
{
    juce::Image::BitmapData pixels(spectrogram, juce::Image::BitmapData::writeOnly);
    for (int y = 0; y < spectrogramBins; ++y)
    {
        const auto index = static_cast<size_t>(spectrogramBins - 1 - y) * 2;
        const auto level = unit(std::max(trace[index], trace[index + 1]), -70);
        pixels.setPixelColour(spectrogramNext, y, heat(level));
    }
    spectrogramNext = (spectrogramNext + 1) % spectrogramColumns;
}

void MasterVisualizer::drawSpectrogram(juce::Graphics& g, juce::Rectangle<int> area) const
{
    glass(g, area.toFloat(), orchid);
    area.reduce(5, 5);
    const auto scale = area.removeFromLeft(31);
    auto legend = area.removeFromRight(32);
    area.removeFromRight(4);
    const auto old = spectrogramColumns - spectrogramNext;
    const auto width = area.getWidth() * old / spectrogramColumns;
    g.setOpacity(1.0f);
    g.drawImage(spectrogram, area.getX(), area.getY(), width, area.getHeight(),
                spectrogramNext, 0, old, spectrogramBins);
    if (spectrogramNext != 0)
        g.drawImage(spectrogram, area.getX() + width, area.getY(), area.getWidth() - width, area.getHeight(),
                    0, 0, spectrogramNext, spectrogramBins);
    for (const auto freq : {25, 100, 1000, 14000})
    {
        if (fixed && freq == 25) continue;
        const auto y = std::clamp(area.getBottom() - juce::roundToInt(frequencyPosition(freq) * area.getHeight()),
            area.getY() + 5, area.getBottom() - 6);
        caption(g, freq == 14000 ? "14k" : freq == 1000 ? "1k" : juce::String(freq),
            scale.withHeight(11).withCentre({scale.getCentreX(), y}), orchid, 10);
        g.setColour(juce::Colours::white.withAlpha(0.16f));
        g.drawHorizontalLine(y, static_cast<float>(area.getX()), static_cast<float>(area.getRight()));
    }
    g.setColour(orchid.withAlpha(0.78f));
    g.drawVerticalLine(area.getRight() - 1, static_cast<float>(area.getY()), static_cast<float>(area.getBottom()));
    const auto strip = legend.removeFromLeft(7);
    for (int y = 0; y < strip.getHeight(); ++y)
    {
        g.setColour(heat(1.0f - static_cast<float>(y) / std::max(1, strip.getHeight() - 1)));
        g.drawHorizontalLine(strip.getY() + y, static_cast<float>(strip.getX()), static_cast<float>(strip.getRight()));
    }
    caption(g, "0", legend.removeFromTop(12), secondary, 10);
    caption(g, "-70", legend.removeFromBottom(12), secondary, 10);
}

void MasterVisualizer::drawScope(juce::Graphics& g, juce::Rectangle<int> area) const
{
    const juce::Colour phosphor(0xff8fffac);
    glass(g, area.toFloat(), phosphor);
    area.reduce(8, 6);
    auto axis = area.removeFromBottom(14);
    for (int division = 0; division <= 10; ++division)
    {
        const auto x = area.getX() + area.getWidth() * division / 10;
        g.setColour(phosphor.withAlpha(division % 5 == 0 ? 0.24f : 0.12f));
        g.drawVerticalLine(x, static_cast<float>(area.getY()), static_cast<float>(area.getBottom()));
        if (division % 5 == 0)
        {
            const auto location = std::clamp(x, axis.getX() + 16, axis.getRight() - 16);
            caption(g, juce::String(division * 2) + " ms", axis.withSizeKeepingCentre(36, 12)
                .withCentre({location, axis.getCentreY()}), phosphor.withAlpha(0.80f), 9);
        }
    }
    for (int division = 0; division <= 4; ++division)
    {
        const auto y = area.getY() + area.getHeight() * division / 4;
        g.setColour(phosphor.withAlpha(division == 2 ? 0.32f : 0.13f));
        g.drawHorizontalLine(y, static_cast<float>(area.getX()), static_cast<float>(area.getRight()));
    }
    const auto keys = axis.withSizeKeepingCentre(54, 12).translated(axis.getWidth() / 4, 0);
    caption(g, "L", keys.withTrimmedRight(27), phosphor, 10);
    caption(g, "R", keys.withTrimmedLeft(27), cool, 10);
    if (waveform.rate <= 0) return;
    constexpr auto frames = static_cast<int>(MasterSpectrum::frames);
    const auto count = juce::jlimit(2, frames, juce::roundToInt(waveform.rate * 0.02));
    auto first = frames - count;
    const auto& trigger = waveform.channels[0];
    for (auto i = first; i >= std::max(1, first - count / 2); --i)
        if (trigger[i - 1] <= 0 && trigger[i] > threshold)
        {
            first = i;
            break;
        }
    for (int channel = 0; channel < 2; ++channel)
    {
        juce::Path path;
        for (int x = 0; x < area.getWidth(); ++x)
        {
            const auto at = first + static_cast<float>(x) * (count - 1) / std::max(1, area.getWidth() - 1);
            const auto index = static_cast<int>(at);
            const auto amplitude = juce::jmap(at - index, sample(waveform.channels[channel][index]),
                sample(waveform.channels[channel][std::min(index + 1, frames - 1)]));
            const auto y = area.getCentreY() - std::clamp(amplitude, -1.0f, 1.0f) *
                                              (area.getHeight() - 4) / 2.0f;
            if (x == 0) path.startNewSubPath(static_cast<float>(area.getX()), y);
            else path.lineTo(static_cast<float>(area.getX() + x), y);
        }
        glow(g, path, (channel == 0 ? phosphor : cool).withAlpha(channel == 0 ? 0.95f : 0.83f));
    }
}

void MasterVisualizer::drawStereoField(juce::Graphics& g, juce::Rectangle<int> area) const
{
    const auto pink = modeColours[static_cast<size_t>(Mode::stereoField)];
    glass(g, area.toFloat(), pink);
    const auto diameter = std::min(area.getWidth() - 45, area.getHeight() - 22);
    const auto ring = juce::Rectangle<float>(static_cast<float>(diameter), static_cast<float>(diameter))
                          .withCentre(area.getCentre().toFloat());
    const auto centre = ring.getCentre();
    const auto radius = ring.getWidth() * 0.5f;
    for (const auto fraction : {0.25f, 0.5f, 0.75f, 1.0f})
    {
        g.setColour(pink.withAlpha(fraction == 1.0f ? 0.50f : 0.24f));
        g.drawEllipse(ring.reduced(radius * (1 - fraction)), 1);
    }
    for (int division = 0; division < 8; ++division)
    {
        const auto angle = division * juce::MathConstants<float>::twoPi / 8;
        const juce::Point<float> direction(std::cos(angle), std::sin(angle));
        g.setColour(pink.withAlpha(division % 2 == 0 ? 0.43f : 0.22f));
        g.drawLine({centre, centre + direction * radius}, 1.0f);
    }
    const auto tag = juce::Rectangle<int>(26, 12);
    caption(g, "+M", tag.withCentre({area.getCentreX(), juce::roundToInt(ring.getY()) - 4}), cool, 9);
    caption(g, "-M", tag.withCentre({area.getCentreX(), juce::roundToInt(ring.getBottom()) + 4}), cool, 9);
    caption(g, "-S", tag.withCentre({juce::roundToInt(ring.getX()) - 12, area.getCentreY()}), pink, 9);
    caption(g, "+S", tag.withCentre({juce::roundToInt(ring.getRight()) + 12, area.getCentreY()}), pink, 9);
    std::array<float, 2> energy {};
    if (waveform.rate > 0)
        for (size_t i = 0; i < MasterSpectrum::frames; ++i)
        {
            const auto left = sample(waveform.channels[0][i]);
            const auto right = sample(waveform.channels[1][i]);
            const auto side = (left - right) * 0.5f;
            const auto mid = (left + right) * 0.5f;
            energy[0] += mid * mid;
            energy[1] += side * side;
            if (i % 4 != 0) continue;
            const auto x = std::clamp(side, -1.0f, 1.0f);
            const auto y = std::clamp(mid, -1.0f, 1.0f);
            const auto strength = std::max(std::abs(x), std::abs(y));
            const auto point = centre + juce::Point<float>(x, -y) * radius;
            g.setColour(cool.interpolatedWith(pink, std::clamp(std::abs(x) * 2.0f, 0.0f, 1.0f))
                .withAlpha(0.16f + strength * 0.50f));
            g.fillEllipse(juce::Rectangle<float>(2.3f, 2.3f).withCentre(point));
        }
    const auto margin = std::min(72, (area.getWidth() - diameter) / 2 - 32);
    if (margin < 44) return;
    auto readouts = area.reduced(6, 0);
    for (int channel = 0; channel < 2; ++channel)
    {
        auto card = (channel == 0 ? readouts.removeFromLeft(margin) : readouts.removeFromRight(margin))
            .withSizeKeepingCentre(margin, 47);
        const auto colour = channel == 0 ? cool : pink;
        const auto level = std::sqrt(energy[channel] / MasterSpectrum::frames);
        glass(g, card.toFloat(), colour);
        caption(g, channel == 0 ? "M RMS" : "S RMS", card.removeFromTop(20), colour, 10);
        caption(g, levelText(level), card.removeFromTop(19), text, 15);
    }
}

void MasterVisualizer::drawCorrelation(juce::Graphics& g, juce::Rectangle<int> area) const
{
    glass(g, area.toFloat(), warm);
    auto band = area.reduced(10, 7).withSizeKeepingCentre(area.getWidth() - 20, std::min(100, area.getHeight() - 14));
    const auto active = rms[0] > threshold && rms[1] > threshold;
    const auto colour = correlation < 0 ? juce::Colour(0xffff7478) : mint;
    const auto reading = active ? juce::String(correlation >= 0 ? "+" : "") + juce::String(correlation, 2) :
        juce::String::charToString(0x2014);
    if (fixed) band = area.reduced(10, 2);
    const auto barHeight = fixed ? std::clamp(band.getHeight() / 3, 14, 64) : 20;
    if (fixed)
    {
        const auto readingHeight = std::clamp(band.getHeight() / 3, 20, 68);
        band = band.withSizeKeepingCentre(band.getWidth(), readingHeight + barHeight + 21);
    }
    caption(g, reading, band.removeFromTop(fixed ? band.getHeight() - barHeight - 21 : std::min(39, band.getHeight() - 37)),
            colour, fixed ? std::clamp(area.getHeight() * 0.24f, 20.0f, 34.0f) : 29.0f);
    const auto bar = band.removeFromTop(barHeight).toFloat();
    glass(g, bar, colour);
    const auto track = bar.reduced(6, fixed ? std::min(9, barHeight / 4) : 5);
    juce::ColourGradient palette(juce::Colour(0xffff626f), track.getX(), 0, mint, track.getRight(), 0, false);
    palette.addColour(0.5, warm);
    auto unlit = palette;
    unlit.multiplyOpacity(0.42f);
    g.setGradientFill(unlit);
    g.fillRoundedRectangle(track, 2);
    const auto marker = track.getCentreX() + correlation * track.getWidth() / 2;
    if (active)
    {
        const auto range = juce::Rectangle<float>::leftTopRightBottom(std::min(marker, track.getCentreX()), track.getY(),
            std::max(marker, track.getCentreX()), track.getBottom());
        g.setGradientFill(palette);
        g.fillRect(range);
        g.setColour(colour.brighter(0.3f));
        g.fillRoundedRectangle(juce::Rectangle<float>(4, bar.getHeight() + 4).withCentre({marker, bar.getCentreY()}), 2);
    }
    for (int tick = -4; tick <= 4; ++tick)
    {
        const auto x = juce::roundToInt(track.getCentreX() + tick * track.getWidth() / 8.0f);
        g.setColour(secondary.withAlpha(0.58f));
        g.drawVerticalLine(x, band.getY() + 3.0f, band.getY() + (tick % 4 == 0 ? 9.0f : 6.0f));
        if (tick % 4 == 0)
            caption(g, tick == -4 ? "-1" : tick == 0 ? "0" : "+1",
                juce::Rectangle<int>(24, 12).withCentre({x, band.getY() + 15}), secondary, 10);
    }
}

void MasterVisualizer::drawHistory(juce::Graphics& g, juce::Rectangle<int> area) const
{
    glass(g, area.toFloat(), cool);
    area.reduce(5, 6);
    auto key = area.removeFromBottom(13);
    caption(g, tr("Peak"), key.removeFromLeft(key.getWidth() / 2), orchid);
    caption(g, "RMS", key, mint);
    const auto scale = area.removeFromLeft(25);
    levelGrid(g, area, scale);
    g.setColour(cool.withAlpha(0.16f));
    for (int i = 1; i < 8; ++i)
    {
        const auto x = area.getX() + i * area.getWidth() / 8;
        g.drawVerticalLine(x, static_cast<float>(area.getY()), static_cast<float>(area.getBottom()));
    }
    for (const auto* values : {&peakHistory, &rmsHistory})
    {
        juce::Path path;
        for (size_t i = 0; i < values->size(); ++i)
        {
            const auto x = area.getX() + area.getWidth() * (static_cast<float>(i) / (values->size() - 1));
            const auto y = yAt(area, (*values)[(historyNext + i) % values->size()], -90);
            if (i == 0) path.startNewSubPath(x, y);
            else path.lineTo(x, y);
        }
        const auto colour = values == &peakHistory ? orchid : mint;
        auto fill = path;
        fill.lineTo(area.getBottomRight().toFloat());
        fill.lineTo(area.getBottomLeft().toFloat());
        fill.closeSubPath();
        g.setGradientFill(juce::ColourGradient::vertical(colour.withAlpha(0.28f), colour.withAlpha(0.03f), area));
        g.fillPath(fill);
        glow(g, path, colour);
    }
}

void MasterVisualizer::drawRadial(juce::Graphics& g, juce::Rectangle<int> area) const
{
    glass(g, area.toFloat(), orchid);
    const auto centre = area.getCentre().toFloat();
    const auto radius = static_cast<float>(std::min(area.getWidth() - 65, area.getHeight())) / 2 - 6;
    const auto palette = spectrumColours(area);
    for (const auto ratio : {0.36f, 0.60f, 0.80f, 1.0f})
    {
        const auto size = 2 * radius * ratio;
        const auto ring = juce::Rectangle<float>(size, size).withCentre(centre);
        if (ratio == 0.36f)
        {
            g.setColour(juce::Colour(0xff15122c));
            g.fillEllipse(ring);
        }
        g.setColour(orchid.withAlpha(ratio == 1.0f ? 0.52f : 0.23f));
        g.drawEllipse(ring, 1);
    }
    constexpr auto spokes = MasterSpectrum::points / 2;
    constexpr auto fullCircle = juce::MathConstants<float>::twoPi;
    for (size_t i = 0; i < spokes; ++i)
    {
        const auto position = static_cast<float>(i) / (spokes - 1);
        const auto angle = (0.055f + 0.89f * position) * fullCircle;
        const juce::Point<float> direction(std::sin(angle), -std::cos(angle));
        const auto intensity = unit(std::max(trace[2 * i], trace[2 * i + 1]), -78);
        const auto start = centre + direction * (radius * 0.38f);
        const auto end = centre + direction * (radius * (0.39f + 0.61f * intensity));
        const auto colour = palette.getColourAtPosition(position);
        g.setColour(colour.withAlpha(0.13f));
        g.drawLine({start, centre + direction * radius}, 0.8f);
        g.setColour(colour.withAlpha(0.18f + intensity * 0.48f));
        g.drawLine({start, end}, 2.6f);
        g.setColour(colour.withAlpha(std::min(1.0f, 0.18f + intensity)));
        g.drawLine({start, end}, 1.0f);
        if (intensity > 0.15f)
            g.fillEllipse(juce::Rectangle<float>(2, 2).withCentre(end));
    }
    const auto strongest = std::max_element(trace.begin(), trace.end());
    const auto index = static_cast<float>(std::distance(trace.begin(), strongest));
    const auto frequency = 25.0f * std::pow(14000.0f / 25.0f, index / (trace.size() - 1));
    const auto readout = *strongest <= -78 ? juce::String::charToString(0x2014) :
        frequency >= 1000 ? juce::String(frequency / 1000, 1) + "k" : juce::String(juce::roundToInt(frequency));
    caption(g, readout, juce::Rectangle<int>(juce::roundToInt(radius * 0.72f), 15).withCentre(centre.roundToInt()),
        text, 12);
    caption(g, "25 Hz", area.withWidth(area.getWidth() / 5), palette.getColourAtPosition(0.0), 10);
    caption(g, "14 kHz", area.withTrimmedLeft(area.getWidth() * 4 / 5), palette.getColourAtPosition(1.0), 10);
}

void MasterVisualizer::drawLoudness(juce::Graphics& g, juce::Rectangle<int> area) const
{
    glass(g, area.toFloat(), mint);
    area.reduce(8, 6);
    const std::array labels {tr("Momentary") + " LUFS", tr("Short term") + " LUFS", tr("True peak") + " dBTP"};
    // Keep the compact lane legible without squeezing the unit or the decimal.
    const auto large = area.getWidth() >= 220 && area.getHeight() >= 72;
    const auto normal = area.getWidth() >= 165;
    const auto labelSize = large ? 16.0f : normal ? 14.0f : 12.0f;
    const auto valueSize = large ? 18.0f : normal ? 15.0f : 13.0f;
    const auto height = area.getHeight() / static_cast<int>(labels.size());
    for (size_t i = 0; i < labels.size(); ++i)
    {
        auto row = area.removeFromTop(height);
        const auto value = loudness[i];
        const auto reading = !value ? juce::String::charToString(0x2014) : std::isfinite(*value) ?
            juce::String(*value, 1) : juce::String::fromUTF8("-\xe2\x88\x9e");
        g.setFont(juce::FontOptions(valueSize, juce::Font::bold));
        g.setColour(i == 2 && value.value_or(-1.0) >= 0.0 ? red : colourPalettes.front().foreground);
        g.drawFittedText(reading, row.removeFromRight(large ? 64 : normal ? 54 : 42), juce::Justification::centredRight, 1);
        g.setFont(juce::FontOptions(labelSize));
        g.setColour(colourPalettes.front().secondary);
        g.drawFittedText(labels[i], row, juce::Justification::centredLeft, 1);
    }
}
}
