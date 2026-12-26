#include "PrismChoirVisual.h"

namespace studio
{
namespace
{
constexpr float turn = juce::MathConstants<float>::twoPi;
constexpr std::array<unsigned, 12> stainedGlass {
    0xff73dfcf, 0xff90cced, 0xff7498f2, 0xffa3a0ff, 0xffc691e8, 0xffec95c9,
    0xffec91a3, 0xfff3b98b, 0xffe9d598, 0xffc4dea2, 0xffa4deac, 0xff80dfb5
};
constexpr std::array noteNames {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
constexpr std::array octaveHz {65.406f, 130.813f, 261.626f, 523.251f, 1046.50f};
const auto ice = juce::Colour(0xffa9d6e4);

float spectrumX(juce::Rectangle<float> field, float hz)
{
    const auto position = std::clamp(std::log2(std::max(60.f, hz) / octaveHz.front()) / 4.15f, 0.f, 1.f);
    return field.getX() + field.getWidth() * position;
}

juce::Rectangle<float> plot(juce::Rectangle<float> bounds) { return bounds.reduced(44.f, 18.f).withTrimmedBottom(33.f); }

juce::Colour pitchColour(int midi)
{
    return juce::Colour(stainedGlass[static_cast<size_t>((midi % 12 + 12) % 12)]);
}
}

PrismChoirVisual::PrismChoirVisual(PrismChoir& processor, PluginParameterDraft<PrismChoir::Sound>& values)
    : choir(processor), draft(values)
{
    setTitle(tr("Prism choir pitch field"));
    setMouseCursor(juce::MouseCursor::CrosshairCursor);
    setSize(896, 300);
    startTimerHz(30);
}

float PrismChoirVisual::tone() const { return draft.parameter(choir.control(xControl)).getValue(); }
float PrismChoirVisual::depth() const { return draft.parameter(choir.control(yControl)).getValue(); }

void PrismChoirVisual::resized()
{
    if (getWidth() <= 0 || getHeight() <= 0) return;
    ground = juce::Image(juce::Image::ARGB, getWidth(), getHeight(), true);
    juce::Graphics g(ground);
    paintGround(g, getLocalBounds().toFloat());
}

void PrismChoirVisual::paintGround(juce::Graphics& g, juce::Rectangle<float> bounds) const
{
    reverbLab::screen(g, bounds);
    const auto glass = bounds.reduced(static_cast<float>(reverbLab::screenGlassInset));
    juce::Path clipping;
    clipping.addRoundedRectangle(glass, 6.f);
    g.reduceClipRegion(clipping);
    juce::ColourGradient dark(juce::Colour(0xff173443), glass.getCentreX(), glass.getBottom(),
                              juce::Colour(0xff090916), glass.getX(), glass.getY(), true);
    dark.addColour(.48, juce::Colour(0xff19172d));
    dark.addColour(.83, juce::Colour(0xff101425));
    g.setGradientFill(dark);
    g.fillRect(glass);

    const auto field = plot(bounds);
    const auto base = field.getBottom() - 6.f;
    const auto apex = field.getY() + 16.f;
    const auto centre = field.getCentreX();
    for (int i = 0; i < 17; ++i)
    {
        const auto step = static_cast<float>(i);
        const auto origin = field.getX() + field.getWidth() * (step + .5f) / 17.f;
        const auto tip = centre + (origin - centre) * .88f;
        juce::Path lancet;
        lancet.startNewSubPath(origin - 29.f, base);
        lancet.cubicTo(origin - 30.f, base - 70.f, tip - 19.f, apex + 53.f, tip, apex + 8.f);
        lancet.cubicTo(tip + 19.f, apex + 53.f, origin + 30.f, base - 70.f, origin + 29.f, base);
        lancet.closeSubPath();
        const auto pigment = pitchColour(48 + i);
        juce::ColourGradient enamel(pigment.withAlpha(i % 2 == 0 ? .105f : .067f), origin, base,
                                    pigment.withAlpha(.012f), tip, apex, false);
        g.setGradientFill(enamel);
        g.fillPath(lancet);
        g.setColour(pigment.withAlpha(.12f));
        g.strokePath(lancet, juce::PathStrokeType(.75f));
    }

    for (int i = 0; i < 8; ++i)
    {
        const auto fraction = static_cast<float>(i) / 8.f;
        const auto y = base - 21.f * fraction * static_cast<float>(i);
        if (y < field.getY()) continue;
        g.setColour(ice.withAlpha(.07f));
        g.drawLine(field.getX(), y, field.getRight(), y, .75f);
    }
    const juce::Rectangle<float> rosette {centre - 78.f, field.getCentreY() - 67.f, 156.f, 134.f};
    for (int i = 0; i < 3; ++i)
    {
        g.setColour(ice.withAlpha(.09f));
        g.drawEllipse(rosette.reduced(static_cast<float>(i) * 16.f, static_cast<float>(i) * 12.f), .8f);
    }
    for (int i = 0; i < 12; ++i)
    {
        const auto angle = turn * static_cast<float>(i) / 12.f;
        const auto a = rosette.getCentre() + juce::Point<float>{std::cos(angle) * 36.f, std::sin(angle) * 31.f};
        const auto b = rosette.getCentre() + juce::Point<float>{std::cos(angle) * 83.f, std::sin(angle) * 71.f};
        g.setColour(pitchColour(i).withAlpha(.19f));
        g.drawLine({a, b}, .75f);
    }
    g.setColour(ice.withAlpha(.20f));
    g.drawLine(field.getX(), base, field.getRight(), base, 1.f);
    g.setFont(juce::FontOptions(12.f, juce::Font::bold));
    for (size_t index = 0; index < octaveHz.size(); ++index)
    {
        const auto x = spectrumX(field, octaveHz[index]);
        g.setColour(ice.withAlpha(.16f));
        g.drawLine(x, field.getY() + 14.f, x, base + 4.f, .65f);
        g.setColour(ice.withAlpha(.75f));
        const juce::Rectangle<float> label {x - 14.f, base + 7.f, 28.f, 13.f};
        g.drawText("C" + juce::String(static_cast<int>(index) + 2), label.toNearestInt(), juce::Justification::centred);
    }
}

void PrismChoirVisual::paintVoice(juce::Graphics& g, juce::Rectangle<float> field,
                                 PrismChoir::VoiceLight voice, size_t index) const
{
    if (voice.frequency < 60.f || voice.level < .0005f) return;
    const auto note = juce::roundToInt(69.f + 12.f * std::log2(voice.frequency / 440.f));
    const auto color = pitchColour(note).interpolatedWith(juce::Colour(0xfff7d5ff), tone() * .18f);
    const auto brightness = std::clamp(std::sqrt(voice.level * 3.5f), .04f, 1.f);
    const auto x = spectrumX(field, voice.frequency);
    const auto base = field.getBottom() - 6.f;
    const auto height = std::lerp(33.f, field.getHeight() * .82f, brightness) * (.87f + .13f * depth());
    const auto swing = std::sin(shimmer * .9f + static_cast<float>(index) * 1.8f) * (14.f + 14.f * depth());
    const auto crown = juce::Point<float>{x + swing, base - height};
    const auto reach = 35.f + 74.f * brightness;
    const auto pigment = color.withAlpha(.20f + .35f * brightness);

    juce::ColourGradient glow(color.withAlpha(.26f * brightness), crown.x, crown.y,
                              color.withAlpha(0.f), crown.x + reach * .65f, crown.y, true);
    g.setGradientFill(glow);
    g.fillEllipse(juce::Rectangle<float>(reach * 1.3f, reach * 1.3f).withCentre(crown));

    juce::Path body;
    body.startNewSubPath(x - 12.f, base);
    body.cubicTo(x - reach, base - height * .25f, crown.x - reach * .78f, crown.y + 4.f, crown.x, crown.y);
    body.cubicTo(crown.x + reach * .60f, crown.y + 1.f, x + reach * .65f, base - height * .60f, x + 12.f, base);
    body.closeSubPath();
    juce::ColourGradient ribbon(pigment, crown.x, crown.y, color.withAlpha(.02f), x, base, false);
    ribbon.addColour(.46, color.withRotatedHue(.07f).withAlpha(.20f * brightness));
    g.setGradientFill(ribbon);
    g.fillPath(body);
    g.setColour(color.withAlpha(.43f * brightness));
    g.strokePath(body, juce::PathStrokeType(.95f, juce::PathStrokeType::curved));

    for (int filament = 0; filament < 14; ++filament)
    {
        const auto splay = (static_cast<float>(filament) - 6.5f) / 6.5f;
        const auto offset = splay * reach;
        const auto tip = juce::Point<float>{crown.x + offset * .37f, crown.y + splay * splay * height * .35f};
        juce::Path ray;
        ray.startNewSubPath(x + offset * .18f, base);
        ray.cubicTo(x + offset * 1.03f, base - height * .44f, tip.x + swing * .76f, tip.y + height * .27f, tip.x, tip.y);
        g.setColour(color.interpolatedWith(juce::Colours::white, .28f)
                         .withAlpha((filament % 4 == 0 ? .54f : .27f) * brightness));
        g.strokePath(ray, juce::PathStrokeType(filament % 4 == 0 ? 1.2f : .72f));
        if (filament % 3 == 0)
            g.fillEllipse(juce::Rectangle<float>(2.6f, 2.6f).withCentre(tip));
    }

    juce::Path diamond;
    diamond.startNewSubPath(crown.x, crown.y - 5.f);
    diamond.lineTo(crown.x + 4.f, crown.y);
    diamond.lineTo(crown.x, crown.y + 5.f);
    diamond.lineTo(crown.x - 4.f, crown.y);
    diamond.closeSubPath();
    g.setColour(color.brighter(.30f).withAlpha(.42f + .44f * brightness));
    g.fillPath(diamond);
    g.setColour(color.withAlpha(.74f));
    g.fillEllipse(x - 2.4f, base - 2.4f, 4.8f, 4.8f);
}

void PrismChoirVisual::paintChroma(juce::Graphics& g, juce::Rectangle<float> field) const
{
    const auto strip = juce::Rectangle<float>(std::min(490.f, field.getWidth() * .86f), 20.f)
        .withCentre({field.getCentreX(), getHeight() - 22.f});
    const auto width = strip.getWidth() / 12.f;
    g.setFont(juce::FontOptions(11.f, juce::Font::bold));
    for (size_t i = 0; i < active.chroma.size(); ++i)
    {
        const auto x = strip.getX() + static_cast<float>(i) * width;
        const auto cell = juce::Rectangle<float>(x, strip.getY(), width, strip.getHeight()).reduced(3.f, 1.f);
        const auto color = pitchColour(static_cast<int>(i));
        const auto power = std::clamp(active.chroma[i] * 1.6f, 0.f, 1.f);
        g.setColour(color.withAlpha(.06f + .28f * power));
        g.fillRoundedRectangle(cell, 3.f);
        g.setColour(color.withAlpha(.19f + .59f * power));
        g.drawRoundedRectangle(cell, 3.f, .8f);
        g.setColour(color.withAlpha(.61f + .39f * power));
        g.drawText(juce::String::fromUTF8(noteNames[i]), cell.toNearestInt(), juce::Justification::centred);
    }
}

void PrismChoirVisual::paint(juce::Graphics& g)
{
    if (ground.isValid()) g.drawImageAt(ground, 0, 0);
    const auto bounds = getLocalBounds().toFloat();
    const auto field = plot(bounds);
    juce::Graphics::ScopedSaveState saved(g);
    juce::Path rim;
    rim.addRoundedRectangle(bounds.reduced(static_cast<float>(reverbLab::screenGlassInset)), 6.f);
    g.reduceClipRegion(rim);
    for (size_t i = 0; i < active.voices.size(); ++i) paintVoice(g, field, active.voices[i], i);
    paintChroma(g, field);
}

void PrismChoirVisual::edit(juce::Point<float> point)
{
    const auto field = plot(getLocalBounds().toFloat());
    if (field.isEmpty()) return;
    const auto x = std::clamp((point.x - field.getX()) / field.getWidth(), 0.f, 1.f);
    const auto y = std::clamp(1.f - (point.y - field.getY()) / field.getHeight(), 0.f, 1.f);
    draft.parameter(choir.control(xControl)).setValueNotifyingHost(x);
    draft.parameter(choir.control(yControl)).setValueNotifyingHost(y);
    repaint();
}

void PrismChoirVisual::mouseDown(const juce::MouseEvent& e) { if (e.mods.isLeftButtonDown()) edit(e.position); }
void PrismChoirVisual::mouseDrag(const juce::MouseEvent& e) { if (e.mods.isLeftButtonDown()) edit(e.position); }

void PrismChoirVisual::timerCallback()
{
    const auto now = choir.scene();
    for (size_t i = 0; i < active.voices.size(); ++i)
    {
        if (now.voices[i].frequency > 0.f) active.voices[i].frequency = now.voices[i].frequency;
        active.voices[i].level = std::lerp(active.voices[i].level, now.voices[i].level, .28f);
    }
    for (size_t i = 0; i < active.chroma.size(); ++i)
        active.chroma[i] = std::lerp(active.chroma[i], now.chroma[i], .24f);
    shimmer += .04f;
    if (shimmer >= turn / .9f) shimmer -= turn / .9f;
    repaint();
}
}
