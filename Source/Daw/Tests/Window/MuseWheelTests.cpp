#include "../../MuseWheel.h"
#include "../../GuitarTabScore.h"
#include <cstdio>

namespace studio
{
namespace
{
bool saveMusePreview(const juce::Image& image, const juce::String& name)
{
    const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_MUSE_SCREENSHOTS", {});
    if (!juce::File::isAbsolutePath(path)) return true;
    const juce::File folder(path);
    if (folder.createDirectory().failed()) return false;
    auto out = folder.getChildFile(name + ".png").createOutputStream();
    return out && out->setPosition(0) && out->truncate().wasOk() &&
           juce::PNGImageFormat().writeImageToStream(image, *out);
}

bool checkWheelRotation()
{
    MuseChart chart;
    MuseWheel wheel;
    wheel.setSize(222, 256);
    int degree = 6, changes = 0, root = 2;
    const auto refresh = [&] {
        const auto chords = guitarChordsInKey({root, 3}, true);
        chart.setScale(root, chords, true);
        wheel.update(chords, degree, -1, chart);
    };
    wheel.selectDegree = [&](int index) { ++changes; degree = index; refresh(); };
    wheel.transposeScale = [&](int shift) { root = (root + shift + 12) % 12; refresh(); };
    refresh();

    // Cross the angle discontinuity at six o'clock and the end of the scale
    // in the same gesture. Mouse-up must not select the pitch under the cursor.
    const auto drag = [&](int start, int end) {
        const auto now = juce::Time::getCurrentTime();
        const auto event = [&](int pitch, bool held, bool moved) {
            return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), wheel.pitchCentre(pitch),
                juce::ModifierKeys(held ? juce::ModifierKeys::leftButtonModifier : 0), 0, 0, 0, 0, 0,
                &wheel, &wheel, now, wheel.pitchCentre(start), now, 1, moved);
        };
        wheel.mouseDown(event(start, true, false));
        wheel.mouseDrag(event(end, true, true));
        wheel.mouseUp(event(end, false, true));
    };
    drag(5, 7);
    if (degree != 0 || changes != 1 || root != 2) return false;
    drag(7, 5);
    if (degree != 6 || changes != 2 || root != 2) return false;

    auto* transpose = dynamic_cast<juce::Button*>(wheel.findChildWithID("muse-wheel-transpose"));
    if (!transpose || !transpose->onClick || transpose->getToggleState()) return false;
    transpose->onClick();
    if (!transpose->getToggleState() || !wheel.keyPressed(juce::KeyPress(juce::KeyPress::rightKey)) ||
        root != 3 || degree != 6 || changes != 2) return false;
    if (!wheel.keyPressed(juce::KeyPress(juce::KeyPress::leftKey)) || root != 2 || changes != 2) return false;
    transpose->onClick();
    return wheel.keyPressed(juce::KeyPress(juce::KeyPress::rightKey)) && root == 2 && degree == 0 && changes == 3;
}

bool renderWheel(int palette)
{
    MuseChart chart;
    MuseWheel wheel;
    const auto chords = guitarChordsInKey({2, 3}, true); // Am7 in D Dorian
    chart.setScale(2, chords, true);
    chart.showSource = true;
    chart.sourcePitches = (1u << 2) | (1u << 9);
    juce::Image sheet(juce::Image::RGB, 3 * 222 + 2 * 12, 256 + 12 + 194, true);
    {
        juce::Graphics g(sheet);
        g.fillAll(background);
        int x = 0;
        for (auto labels : {MuseLabels::notes, MuseLabels::degrees, MuseLabels::both})
        {
            chart.labels = labels;
            wheel.update(chords, 4, -1, chart);
            for (const bool compact : {false, true})
            {
                wheel.setSize(compact ? 194 : 222, compact ? 194 : 256);
                int left = -1;
                for (auto id : {"muse-wheel-previous", "muse-wheel-play", "muse-wheel-next", "muse-wheel-transpose"})
                {
                    const auto* button = wheel.findChildWithID(id);
                    if (!button || !button->isVisible() || button->getWidth() != 20 || button->getHeight() != 20 ||
                        button->getBottom() != wheel.getHeight() - 13 || (left >= 0 && button->getX() != left)) return false;
                    left = button->getRight() + 1;
                }
                if (!compact && left - 1 != wheel.getWidth() - 13) return false;
                const auto snapshot = wheel.createComponentSnapshot(wheel.getLocalBounds());
                if (snapshot.isNull()) return false;
                for (int pitch = 0; pitch < 12; ++pitch)
                {
                    const auto centre = wheel.pitchCentre(pitch).roundToInt();
                    bool lit = false;
                    for (int dy = -5; dy <= 5 && !lit; ++dy)
                        for (int dx = -5; dx <= 5 && !lit; ++dx)
                            lit = snapshot.getPixelAt(centre.x + dx, centre.y + dy) == chart.chordColour();
                    if (lit != ((chords[4].tones & (1u << pitch)) != 0)) return false;
                }
                g.drawImageAt(snapshot, x + (222 - wheel.getWidth()) / 2, compact ? 268 : 0);
            }
            x += 222 + 12;
        }
    }
    if (sheet.getPixelAt(223, 0) != background) return false;
    return saveMusePreview(sheet, "wheel-theme-" + juce::String(palette));
}

bool renderMusicScore()
{
    const AutoScore notes {
        {.25, .5, 0}, {.75, 1., 36}, {1.25, 1.5, 40},
        {1.75, 2., 52}, {1.75, 2., 56}, {1.75, 2., 59}, {1.75, 2., 62},
        {2.25, 2.5, 65}, {2.75, 3., 76}, {3.25, 3.5, 127}
    };
    constexpr int header = 80;
    juce::Image sheet(juce::Image::RGB, header + 640, 124, true);
    {
        juce::Graphics g(sheet);
        g.fillAll(panel);
        auto area = sheet.getBounds();
        guitartab::paintClef(g, area.removeFromLeft(header));
        guitartab::paintStaff(g, area, {120, {}, {}}, 160., notes);
    }
    // At 160 px/s each attack lands 80 px after the previous one. Check
    // inside the heads, away from stems, staff, ledger lines and bar lines.
    const auto head = [&](int index, int y) {
        return sheet.getPixelAt(header + 40 + 80 * index, y + 1) == text;
    };
    if (!head(0, 86) || !head(1, 114) || !head(2, 106) || !head(4, 46) || !head(5, 22) || !head(6, 42))
        return false;
    for (int y : {78, 70, 62, 54})
        if (!head(3, y)) return false;
    int clefInk = 0;
    for (int x = 0; x < header; ++x)
        for (int y = 0; y < sheet.getHeight(); ++y)
        {
            const auto pixel = sheet.getPixelAt(x, y);
            if (x < header - 43 && pixel != panel) return false;
            if (pixel == text) ++clefInk;
        }
    return clefInk > 20 && sheet.getPixelAt(header + 320, 49) != panel &&
           saveMusePreview(sheet, isLightScheme() ? "music-score-light" : "music-score-dark");
}
}

bool testMuseWheelGraphics()
{
    const auto failure = [](const char* check, int palette = -1) {
        std::fprintf(stderr, "Muse graphics failed (%s, palette %d)\n", check, palette);
        return false;
    };
    if (!checkWheelRotation()) return failure("wheel input");
    for (size_t i = 0; i < colourPalettes.size(); ++i)
    {
        const juce::ScopedValueSetter palette(interfaceColours, colourPalettes[i]);
        if (!renderWheel(static_cast<int>(i))) return failure("wheel", static_cast<int>(i));
        const auto scheme = static_cast<AppPreferences::ColourScheme>(i);
        if ((scheme == AppPreferences::ColourScheme::oceanBlue || scheme == AppPreferences::ColourScheme::windowsLight) &&
            !renderMusicScore()) return failure("music score", static_cast<int>(i));
    }
    return true;
}
}
