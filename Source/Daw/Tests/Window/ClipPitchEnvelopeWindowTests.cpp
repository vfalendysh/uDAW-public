#include "../../Editor/Editor.h"
#include "../../ClipPitchEnvelopeView.h"
#include "FindSettingsControl.h"
#include "DispatchWindowMessages.h"
#include <cstdio>

namespace studio::app
{
bool Editor::testClipPitchEnvelopeWindow()
{
   #if JUCE_WINDOWS
    const auto fail = [](const char* check) { std::fprintf(stderr, "Transposition envelope window: %s\n", check); return false; };
    const auto original = session.snapshot().front();
    auto source = std::make_shared<AudioSource>();
    source->rate = 48000;
    source->name = "Envelope audition";
    source->samples.setSize(1, 96000);
    for (int i = 0; i < source->frameCount(); ++i)
        source->samples.setSample(0, i, static_cast<float>(.2 * std::sin(i * juce::MathConstants<double>::twoPi * 200 / source->rate)));
    Session::buildPeaks(*source);
    int index = -1;
    if (session.pasteClip({source, 3, .1, 1.9}, original.track, 3, index).isNotEmpty()) return fail("could not stage tone");
    const juce::ScopeGuard cleanup{[&] {
        if (pitchEnvelopeWindow && pitchEnvelopeWindow->isCurrentlyModal()) pitchEnvelopeWindow->exitModalState(0);
        if (waveformEditorWindow && waveformEditorWindow->isCurrentlyModal()) waveformEditorWindow->exitModalState(0);
        session.removeClips({index}, RippleMode::off);
        timeline.select(0, original.track);
        midiEdited();
    }};
    midiEdited();
    timeline.select(index, original.track);
    runCommand(editWaveformEditor);
    if (!waveformEditorWindow || !waveformEditorWindow->isShowing()) return fail("could not open Waveform Editor");
    const auto revision = session.revision();
    const auto clip = session.snapshot()[static_cast<size_t>(index)];
    auto* entry = findSettingsControl<juce::TextButton>(*waveformEditorWindow->getContentComponent(), tr("Transposition envelope"));
    if (!entry || !entry->isEnabled() || entry->getHeight() != SettingsPanel::rowHeight) return fail("Waveform Editor entry not available");
    const auto view = [&]() -> ClipPitchEnvelopeView* {
        return pitchEnvelopeWindow && pitchEnvelopeWindow->isShowing() ?
            dynamic_cast<ClipPitchEnvelopeView*>(pitchEnvelopeWindow->getContentComponent()) : nullptr;
    };
    const auto action = [&](const char* name) -> juce::TextButton* {
        auto* form = view();
        return form ? findSettingsControl<juce::TextButton>(*form, tr(name)) : nullptr;
    };
    const auto fill = [&] {
        auto* form = view();
        if (!form) return false;
        auto* add = action("Add point");
        auto* points = findSettingsControl<juce::ComboBox>(*form, tr("Point"));
        auto* amount = findSettingsControl<juce::Slider>(*form, tr("Semitones"));
        auto* time = findSettingsControl<juce::Slider>(*form, tr("Time from clip start"));
        if (!add || !points || !amount || !time || amount->getX() != time->getX() || amount->getX() != points->getX()) return false;
        for (const auto shift : std::array{-6, 5, 12})
        {
            add->onClick();
            amount->setValue(shift, juce::sendNotificationSync);
        }
        points->setSelectedId(2, juce::sendNotificationSync);
        time->setValue(.8, juce::sendNotificationSync);
        auto* apply = action("Apply");
        auto* cancel = action("Cancel");
        return points->getNumItems() == 3 && amount->isEnabled() && apply && apply->isEnabled() && cancel &&
            apply->getWidth() == settingsButtonWidth && apply->getHeight() == settingsFooterHeight &&
            apply->getX() - cancel->getRight() == SettingsPanel::padding;
    };

    entry->onClick();
    if (!view() || !pitchEnvelopeWindow->isCurrentlyModal() || !fill()) return fail("could not edit three pitch points");
    auto* graph = findSettingsControl<juce::Component>(*view(), tr("Transposition envelope graph"));
    auto* points = findSettingsControl<juce::ComboBox>(*view(), tr("Point"));
    if (!graph || !points || !graph->keyPressed(juce::KeyPress(juce::KeyPress::F10Key, juce::ModifierKeys::shiftModifier, 0))
        || !juce::PopupMenu::dismissAllActiveMenus() || points->getNumItems() != 3 || session.revision() != revision)
        return fail("dismissing the point menu changed the draft or project");
    auto* audition = action("Preview");
    if (!audition) return fail("missing rendered preview");
    audition->onClick();
    if (!dispatchWindowMessagesUntil([&] { return session.isPreviewingAudio(); })) return fail("preview produced no audition audio");
    action("Cancel")->onClick();
    if (!dispatchWindowMessagesUntil([&] { return !view(); }) || session.revision() != revision ||
        session.snapshot()[static_cast<size_t>(index)] != clip) return fail("cancel changed the source or project history");

    entry->onClick();
    if (!fill()) return fail("could not reopen a fresh editor draft");
    const auto folder = juce::SystemStats::getEnvironmentVariable("UDAW_PITCH_ENVELOPE_SCREENSHOTS", {});
    if (folder.isNotEmpty())
    {
        if (!juce::File::isAbsolutePath(folder)) return fail("screenshot path must be absolute");
        const juce::File target(folder);
        const auto file = target.getChildFile("ClipPitchEnvelope.png");
        if (target.createDirectory().failed() || (file.existsAsFile() && !file.deleteFile())) return fail("could not create capture destination");
        auto stream = file.createOutputStream();
        if (!stream || !juce::PNGImageFormat().writeImageToStream(view()->createComponentSnapshot(view()->getLocalBounds()), *stream))
            return fail("could not capture the rendered envelope dialog");
        std::fprintf(stderr, "Transposition envelope dialog %d x %d, footer %d x %d, gap %d px\n",
            view()->getWidth(), view()->getHeight(), action("Apply")->getWidth(), action("Apply")->getHeight(),
            action("Apply")->getX() - action("Cancel")->getRight());
    }
    action("Apply")->onClick();
    if (!dispatchWindowMessagesUntil([&] { return !view() && (!waveformEditorWindow || !waveformEditorWindow->isShowing()); }))
        return fail("apply did not complete before closing the editors");
    const auto finished = session.snapshot()[static_cast<size_t>(index)];
    if (session.revision() == revision || finished.start != clip.start || finished.duration() != clip.duration() ||
        visibleClipPitchEnvelope(finished).size() != 3 || !session.undo() || session.snapshot()[static_cast<size_t>(index)] != clip)
        return fail("apply or undo did not preserve the clip timing or original source");
   #endif
    return true;
}
}
