#include "../../Editor/Editor.h"
#include "DispatchWindowMessages.h"

namespace studio::app
{
bool Editor::testSamplerRootWindow()
{
   #if JUCE_WINDOWS
    const auto fail = [](const char* detail) { std::fprintf(stderr, "Sampler root window: %s\n", detail); return false; };
    const auto opening = session.arrangement();
    const auto rate = session.sampleRate();
    const auto find = [](auto&& self, juce::Component& item, const char* id) -> juce::Component* {
        if (item.getComponentID() == id) return &item;
        for (auto* child : item.getChildren())
            if (auto* found = self(self, *child, id)) return found;
        return nullptr;
    };
    const auto folder = juce::SystemStats::getEnvironmentVariable("UDAW_SAMPLER_ROOT_SCREENSHOTS", {});
    const auto capture = [&](juce::Component& view, const char* name) {
        if (!juce::File::isAbsolutePath(folder)) return true;
        const juce::File output(folder);
        if (output.createDirectory().failed()) return false;
        auto stream = output.getChildFile(name).createOutputStream();
        return stream && stream->setPosition(0) && stream->truncate().wasOk() &&
            juce::PNGImageFormat().writeImageToStream(view.createComponentSnapshot(view.getLocalBounds()), *stream);
    };

    for (const bool tonal : {true, false})
    {
        auto source = std::make_shared<AudioSource>();
        source->rate = rate;
        source->name = tonal ? "Held A4" : "Silent trim";
        source->samples.setSize(2, static_cast<int>(rate * 0.6));
        for (int channel = 0; channel < 2; ++channel)
            for (int i = 0; i < source->frameCount(); ++i)
                source->samples.setSample(channel, i, tonal ?
                    static_cast<float>(0.3 * std::sin(juce::MathConstants<double>::twoPi * 440 * i / rate)) : 0.f);
        Session::buildPeaks(*source);
        int clip = -1;
        if (session.pasteClip({source, 0, 0.1, 0.52}, 0, 1.2, clip).isNotEmpty())
            return fail("could not set up the sample clip");
        midiEdited();
        timeline.select(clip, 0);
        if (!enabledCommand(editSendToSampler)) return fail("Send to Sampler was disabled");
        runCommand(editSendToSampler);
        if (!dispatchWindowMessagesUntil([&] { return !stretchBusy && samplerWindow && samplerWindow->isShowing(); }))
            return fail("Send to Sampler did not open its editor");
        auto* view = samplerWindow->getContentComponent();
        auto* slider = view ? dynamic_cast<juce::Slider*>(find(find, *view, "sampler-root")) : nullptr;
        auto* feedback = view ? dynamic_cast<juce::Label*>(find(find, *view, "sampler-root-estimate")) : nullptr;
        auto* play = view ? dynamic_cast<juce::TextButton*>(find(find, *view, "sampler-preview-root")) : nullptr;
        auto* apply = view ? dynamic_cast<juce::TextButton*>(find(find, *view, "sampler-apply")) : nullptr;
        auto* cancel = view ? dynamic_cast<juce::TextButton*>(find(find, *view, "sampler-cancel")) : nullptr;
        const auto tracks = session.arrangement().tracks;
        const auto expected = tonal ? 69 : 60;
        const auto expectedText = tonal ? trf("Detected {0}", {"A4"}) : tr("No stable pitch (C4)");
        if (!slider || !feedback || !play || !apply || !cancel || slider->getValue() != expected ||
            !feedback->isShowing() || feedback->getText() != expectedText ||
            tracks.size() != opening.tracks.size() + 1 || !tracks.back().sampleInstrument || tracks.back().sampleInstrument->root != expected)
        {
            std::fprintf(stderr, "Sampler root window: expected MIDI %d and '%s', got %.1f and '%s'\n",
                         expected, expectedText.toRawUTF8(), slider ? slider->getValue() : -1,
                         feedback ? feedback->getText().toRawUTF8() : "(missing)");
            return false;
        }
        const auto right = apply->getBounds(), left = cancel->getBounds();
        const auto ink = juce::GlyphArrangement::getStringWidthInt(feedback->getFont(), feedback->getText());
        if (right.getWidth() != settingsButtonWidth || right.getHeight() != settingsFooterHeight ||
            left.getWidth() != right.getWidth() || left.getHeight() != right.getHeight() ||
            left.getY() != right.getY() || right.getX() - left.getRight() != SettingsPanel::padding ||
            view->getHeight() - right.getBottom() != SettingsPanel::padding ||
            view->getWidth() - right.getRight() != SettingsPanel::padding ||
            feedback->getX() - slider->getRight() != SettingsPanel::padding ||
            feedback->getY() != slider->getY() || feedback->getHeight() != SettingsPanel::rowHeight ||
            ink > feedback->getWidth() - feedback->getBorderSize().getLeftAndRight())
            return fail("root label or footer bounds");
        if (juce::File::isAbsolutePath(folder))
            std::fprintf(stderr, "Sampler: root text %dpx in %dpx, footer %dx%d, gap %dpx\n",
                         ink, feedback->getWidth(), right.getWidth(), right.getHeight(), right.getX() - left.getRight());
        if (!capture(*view, tonal ? "sampler-root-detected.png" : "sampler-root-fallback.png"))
            return fail("could not capture the rendered sampler editor");

        if (tonal)
        {
            slider->setValue(67, juce::sendNotificationSync);
            for (int preview = 0; preview < 2; ++preview)
            {
                stopSoundPreview();
                play->onClick();
                if (!dispatchWindowMessagesUntil([&] { return session.isPreviewingAudio(); }) || slider->getValue() != 67 ||
                    session.arrangement().tracks.back().sampleInstrument->root != 69)
                    return fail("preview changed or committed the manually chosen root");
            }
            stopSoundPreview();
            apply->onClick();
            if (samplerWindow->isShowing() || session.arrangement().tracks.back().sampleInstrument->root != 67)
                return fail("Apply did not keep the manual root");
            runCommand(editUndo);
            if (session.arrangement().tracks.back().sampleInstrument->root != 69)
                return fail("Undo did not restore the original detected root");
            runCommand(editRedo);
            if (session.arrangement().tracks.back().sampleInstrument->root != 67)
                return fail("Redo did not restore the manual root");
            runCommand(editUndo);
        }
        else
            cancel->onClick();
        if (!session.undo() || !session.undo() || session.snapshot() != opening.clips ||
            session.arrangement().tracks.size() != opening.tracks.size())
            return fail("undo did not restore the opening arrangement");
        samplerWindow.reset();
        timeline.select(0, 0);
        midiEdited();
    }
   #endif
    return true;
}
}
