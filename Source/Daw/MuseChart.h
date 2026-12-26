#pragma once

#include "GuitarNeck.h"

namespace studio
{
enum class MuseLabels { notes, degrees, both };

class MuseChart final : public juce::Component
{
public:
    static inline const auto sourceColour = juce::Colour(0xfff0bb68);

    void setScale(int root, const std::array<GuitarChord, 7>& chords, bool useSevenths)
    {
        scaleRoot = root;
        sevenths = useSevenths;
        pitches = {};
        for (size_t i = 0; i < chords.size(); ++i)
        {
            const auto& chord = chords[i];
            pitches[static_cast<size_t>(chord.root)] = {chord.noteName, chord.degree, i == 0};
        }
    }

    void paint(juce::Graphics& g) override
    {
        if (getWidth() < 120 || getHeight() < 36 || scaleRoot < 0) return;
        if (guitar) paintGuitar(g);
        else paintPiano(g);
    }

    int minimumWidth() const { return guitar ? 780 : 0; }
    juce::Colour chordColour() const { return sevenths ? seventhHighlight : triadHighlight; }

    std::optional<GuitarShape> previewFrets;
    GuitarShape frets {};
    GuitarTuning tuning = guitarTuning;
    std::array<int, 4> notes {};
    int noteCount = 0;
    unsigned sourcePitches = 0, previewChordTones = 0, playingChordTones = 0;
    MuseLabels labels = MuseLabels::notes;
    bool guitar = false, voicing = false, showSource = false;

private:
    struct Pitch
    {
        juce::String name, degree;
        bool root = false;
    };
    std::array<Pitch, 12> pitches;
    static constexpr int lastFret = guitarLastFret;
    static inline const auto scaleHighlight = juce::Colour(0xff81d7ff);
    static inline const auto triadHighlight = juce::Colour(0xffff8e9c);
    static inline const auto seventhHighlight = juce::Colour(0xff77d36e);
    int scaleRoot = -1;
    bool sevenths = false;

    bool heard(int pitch) const { return showSource && (sourcePitches & (1u << pitch)) != 0; }
    bool inScale(int pitch) const { return pitches[static_cast<size_t>(pitch)].degree.isNotEmpty(); }
    bool highlightsChordNote(int pitch, bool selected) const
    {
        const auto tones = previewChordTones != 0 ? previewChordTones : playingChordTones;
        return tones != 0 ? (tones & (1u << pitch)) != 0 : selected;
    }

    void drawPitchLabel(juce::Graphics& g, int pitch, juce::Rectangle<float> bounds, bool stacked) const
    {
        const auto& info = pitches[static_cast<size_t>(pitch)];
        const auto name = info.name.isEmpty() ? juce::String(ChordEvent::roots[static_cast<size_t>(pitch)]) : info.name;
        auto area = bounds.toNearestInt();
        const auto drawLine = [&](const juce::String& caption, juce::Rectangle<int> line) {
            g.drawFittedText(caption, line, juce::Justification::centred, 1, 0.68f);
        };
        if (stacked)
        {
            const auto upper = area.removeFromTop(area.getHeight() / 2);
            drawLine(name, upper);
            drawLine(info.degree, area);
        }
        else if (labels == MuseLabels::degrees) drawLine(info.degree, area);
        else if (labels == MuseLabels::both && info.degree.isNotEmpty()) drawLine(name + " / " + info.degree, area);
        else drawLine(name, area);
    }

    void paintGuitar(juce::Graphics& g) const
    {
        const GuitarNeck board(getLocalBounds());
        board.paint(g, tuning);
        const auto walnut = juce::Colour(0xff352623);
        const auto& neck = board.neck;
        const auto& stringArea = board.stringArea;
        const auto spacing = board.spacing;
        const auto wireX = [&](int fret) { return board.wireX(fret); };

        for (size_t string = 0; string < tuning.size(); ++string)
        {
            const auto y = stringArea.getBottom() - spacing * static_cast<float>(string);
            for (int fret = 0; fret <= lastFret; ++fret)
            {
                const auto pitch = (tuning[string] + fret) % 12;
                const auto voiced = previewFrets ? fret == (*previewFrets)[string]
                    : highlightsChordNote(pitch, voicing && fret == frets[string]);
                const auto sourceNote = heard(pitch);
                if (!inScale(pitch) && !sourceNote && !voiced) continue;
                const auto root = pitches[static_cast<size_t>(pitch)].root;
                const auto start = fret == 0 ? neck.getX() : wireX(fret - 1);
                const auto span = wireX(fret) - start;
                const auto x = start + span * 0.5f;
                const auto diameter = std::clamp(std::min(span - 5.5f, spacing - 8.0f), 5.0f, 23.0f);
                const auto marker = juce::Rectangle<float>(diameter, diameter).withCentre({x, y});
                if (sourceNote)
                {
                    g.setColour(sourceColour);
                    g.drawEllipse(marker.expanded(1.0f), 1.25f);
                }
                const auto featured = voiced || (root && previewChordTones == 0 && playingChordTones == 0);
                g.setColour(voiced ? chordColour() :
                            featured ? scaleHighlight.withBrightness(0.93f) :
                            inScale(pitch) ? juce::Colour(0xff162432).interpolatedWith(scaleHighlight, 0.30f) : walnut.darker(0.65f));
                g.fillEllipse(marker);
                if (inScale(pitch))
                {
                    g.setColour(featured ? juce::Colour(0xffecfff8) : scaleHighlight.withAlpha(0.76f));
                    g.drawEllipse(marker.reduced(0.55f), root ? 1.65f : 0.9f);
                }

                const auto stacked = labels == MuseLabels::both && inScale(pitch);
                g.setColour(featured ? juce::Colour(0xff101a21) : sourceNote && !inScale(pitch) ? sourceColour : juce::Colours::white);
                g.setFont(juce::FontOptions(std::clamp(diameter * (stacked ? 0.47f : 0.62f), 6.0f, 12.0f),
                                            featured ? juce::Font::bold : juce::Font::plain));
                drawPitchLabel(g, pitch, marker.reduced(1.5f, 0.65f), stacked);
            }
        }
    }

    void paintPiano(juce::Graphics& g) const
    {
        // Match the pitch keyboard: 165 mm per octave, 150 mm white key
        // length and 13.5 x 90 mm sharps. Keep the original voicings at C3–B5.
        const auto available = getLocalBounds().toFloat().reduced(4, 6.5f);
        const auto nominal = available.getHeight() * (165.0f / 7.0f) / 150.0f;
        const auto capacity = static_cast<int>(available.getWidth() / nominal);
        const auto full = capacity >= 52;
        const auto octaves = std::clamp(capacity / 7, 3, 7);
        const auto whites = full ? 52 : 7 * octaves;
        const auto first = full ? 21 : 48 - 12 * ((octaves - 3 + 1) / 2);
        const auto last = full ? 108 : first + 12 * octaves - 1;
        const auto stride = std::min(nominal, available.getWidth() / static_cast<float>(whites));
        const auto scale = stride * 7.0f / 165.0f;
        const auto bed = available.withSizeKeepingCentre(stride * whites, 150.0f * scale).translated(0, 2.5f);
        const auto casework = bed.expanded(4).withTop(bed.getY() - 9);
        g.setColour(juce::Colour(0xff14171b));
        g.fillRoundedRectangle(casework, 4);
        g.setColour(juce::Colour(0xff46505b));
        g.drawRoundedRectangle(casework.reduced(0.5f), 4, 1);
        g.setColour(juce::Colour(0xff713c42));
        g.fillRect(bed.getX(), bed.getY() - 1.5f, bed.getWidth(), 2.0f);
        constexpr std::array offsets {0.f, -0.06f, 0.f, 0.06f, 0.f, 0.f, -0.11f, 0.f, 0.f, 0.f, 0.11f, 0.f};
        for (const bool dark : {false, true})
        {
            int index = 0;
            for (int midi = first; midi <= last; ++midi)
            {
                const auto pitch = midi % 12;
                const auto sharp = pitch == 1 || pitch == 3 || pitch == 6 || pitch == 8 || pitch == 10;
                if (sharp == dark)
                {
                    const auto x = bed.getX() + stride * (index + offsets[static_cast<size_t>(pitch)]);
                    const auto width = 13.5f * scale;
                    const auto key = dark ? juce::Rectangle<float>(x - width / 2, bed.getY(), width, 90.0f * scale)
                                          : juce::Rectangle<float>(x + 0.5f, bed.getY(), stride - 1, bed.getHeight());
                    drawKey(g, key, midi, dark);
                }
                if (!sharp) ++index;
            }
        }
    }

    void drawKey(juce::Graphics& g, juce::Rectangle<float> bounds, int note, bool dark) const
    {
        const auto pitch = note % 12;
        const auto root = pitches[static_cast<size_t>(pitch)].root;
        const auto played = heard(pitch);
        const auto selected = voicing && std::find(notes.begin(), notes.begin() + noteCount, note - 48) != notes.begin() + noteCount;
        const auto voiced = highlightsChordNote(pitch, selected);
        const auto scaleKey = inScale(pitch);
        const auto featured = voiced || (root && previewChordTones == 0 && playingChordTones == 0);
        const auto scaleColour = scaleHighlight.withSaturation(0.80f).withBrightness(featured ? 0.92f : 0.59f);
        const auto base = voiced ? chordColour() : scaleKey ? scaleColour : juce::Colour(dark ? 0xff272d33 : 0xffe4e0d6);
        g.setColour(juce::Colour(dark ? 0xff101216 : 0xffc0bcb4));
        g.fillRoundedRectangle(bounds, dark ? 2.3f : 1.6f);
        const auto face = bounds.reduced(dark ? 1.45f : 0.45f, 0).withTrimmedBottom(dark ? 4.0f : 3.2f);
        auto sheen = juce::ColourGradient(base.darker(dark ? 0.12f : 0.16f), face.getTopLeft(),
                                          base.brighter(dark ? 0.28f : 0.21f), face.getBottomLeft(), false);
        sheen.addColour(0.76, base.brighter(dark ? 0.46f : 0.3f));
        g.setGradientFill(sheen);
        g.fillRoundedRectangle(face, dark ? 2.0f : 1.4f);
        if (featured)
        {
            g.setColour(juce::Colour(0xfff3fcff));
            g.drawRoundedRectangle(face.reduced(2.45f), 2, root ? 1.55f : 1.1f);
        }
        if (played)
        {
            g.setColour(sourceColour);
            g.drawRoundedRectangle(face.reduced(0.9f), 2, 1.65f);
        }
        if (!scaleKey && !played && !voiced) return;

        if (face.getHeight() < 22 || face.getWidth() < 5) return;
        auto textArea = dark ? bounds : face.reduced(1.0f, 0);
        textArea.removeFromBottom(5);
        const auto stacked = labels == MuseLabels::both && scaleKey && textArea.getWidth() < 35;
        textArea = textArea.removeFromBottom(stacked ? 23.0f : 17.0f);
        g.setColour(juce::Colour(0xff10212b).interpolatedWith(base, 0.15f));
        g.fillRoundedRectangle(textArea, 2);
        if (root)
        {
            const float x = face.getCentreX(), y = textArea.getY() - 7;
            g.setColour(juce::Colour(0xfff3fcff));
            g.fillEllipse(x - 2.75f, y - 2.75f, 5.5f, 5.5f);
        }
        g.setColour(!scaleKey && played ? sourceColour : juce::Colours::white);
        g.setFont(juce::FontOptions(stacked ? 10.0f : 12.0f, root || voiced ? juce::Font::bold : juce::Font::plain));
        drawPitchLabel(g, pitch, textArea.reduced(dark ? 0.f : 0.75f, 1), stacked);
    }
};
}
