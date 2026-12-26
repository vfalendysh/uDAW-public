#include "DialogAudit.h"
#include "../../Editor/Editor.h"

namespace studio::app
{
namespace
{
void inspect(juce::Component& root, juce::Component& control, juce::Rectangle<int> clip,
             const juce::String& file, juce::OutputStream& report)
{
    const auto bounds = root.getLocalArea(&control, control.getLocalBounds());
    clip = clip.getIntersection(bounds);
    if (clip.isEmpty()) return;
    juce::String kind, caption = control.getTitle();
    if (auto* label = dynamic_cast<juce::Label*>(&control))
    {
        caption = label->getText();
        if (caption.isNotEmpty()) kind = "label";
    }
    else if (auto* button = dynamic_cast<juce::Button*>(&control))
    {
        if (button->getButtonText().isNotEmpty()) caption = button->getButtonText();
        kind = "button";
    }
    else if (auto* field = dynamic_cast<juce::TextEditor*>(&control))
    {
        if (field->getText().isNotEmpty()) kind = "field";
    }
    else if (dynamic_cast<juce::Slider*>(&control)) kind = "slider";
    else if (dynamic_cast<juce::ComboBox*>(&control)) kind = "choice";
    if (kind.isNotEmpty())
        report << file << "\t" << kind << "\t" << int(control.isEnabled()) << "\t" << clip.toString() << "\t"
               << caption.replaceCharacters("\r\n\t", "   ").substring(0, 95) << "\n";
    for (auto* child : control.getChildren())
        if (child->isVisible()) inspect(root, *child, clip, file, report);
}

juce::TabbedComponent* tabsIn(juce::Component& root)
{
    if (auto* tabs = dynamic_cast<juce::TabbedComponent*>(&root)) return tabs;
    for (auto* child : root.getChildren())
        if (child->isVisible())
            if (auto* tabs = tabsIn(*child)) return tabs;
    return nullptr;
}
}

void DialogAudit::snapshot(const juce::String& name, juce::Component& view)
{
    const auto path = scheme + "/" + juce::File::createLegalFileName(name).trimCharactersAtEnd(". ") + ".png";
    const auto file = output.getChildFile(path);
    // Capture transparent views against the actual backing colour of their dialog.
    juce::Image rendered(juce::Image::RGB, view.getWidth(), view.getHeight(), true);
    if (!view.getLocalBounds().isEmpty())
    {
        juce::Graphics paint(rendered);
        paint.fillAll(panel);
        paint.drawImageAt(view.createComponentSnapshot(view.getLocalBounds()), 0, 0);
    }
    auto stream = file.createOutputStream();
    if (view.getLocalBounds().isEmpty() || !stream || !stream->setPosition(0) || stream->truncate().failed() ||
        !juce::PNGImageFormat().writeImageToStream(rendered, *stream))
    {
        std::fprintf(stderr, "Failed to render %s (%d x %d)\n", path.toRawUTF8(), view.getWidth(), view.getHeight());
        ++errors;
        return;
    }
    ++captured;
    report << path << "\tview\t1\t" << view.getLocalBounds().toString() << "\t" << name << "\n";
    inspect(view, view, view.getLocalBounds(), path, report);
}

void DialogAudit::capture(const juce::String& name, juce::Component& view)
{
    if (auto* pages = tabsIn(view); pages && pages->getNumTabs() > 0)
    {
        const auto old = pages->getCurrentTabIndex();
        for (int i = 0; i < pages->getNumTabs(); ++i)
        {
            pages->setCurrentTabIndex(i);
            snapshot(name + " - " + pages->getCurrentTabName(), view);
        }
        pages->setCurrentTabIndex(old);
    }
    else snapshot(name, view);
}

bool testDialogThemes()
{
    const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_DIALOG_THEMES", {});
    if (!juce::File::isAbsolutePath(path)) return false;
    const juce::File output(path);
    if (output.exists() || output.createDirectory().failed()) return false;
    auto log = output.getChildFile("controls.tsv").createOutputStream();
    if (!log) return false;
    const juce::TemporaryFile sandbox(".udaw-theme-test");
    const auto folder = sandbox.getFile();
    if (folder.createDirectory().failed()) return false;
    const juce::ScopeGuard cleanup {[&] { folder.deleteRecursively(); }};
    auto editor = std::make_unique<Editor>(folder.getChildFile("Preferences.json"), false);
    auto session = std::make_unique<Session>();
    session->addTrack("Audio 1");
    session->addTrack("Instrument 1", true);
    DialogAudit audit {*session, session->arrangement(), folder, output, {}, *log};
    auto audio = std::make_shared<AudioSource>();
    audio->rate = 48000;
    audio->name = "Guitar";
    audio->samples.setSize(1, 96000);
    for (int i = 0; i < 96000; ++i)
        audio->samples.setSample(0, i, 0.4f * std::sin(juce::MathConstants<float>::twoPi * 220.0f * i / 48000));
    auto& clip = audit.project.clips.emplace_back();
    clip.source = audio;
    clip.out = 2;
    clip.name = audio->name;
    auto phrase = std::make_shared<MidiPattern>();
    phrase->notes = {{0, .25, 60}, {.5, .25, 62}, {1, .25, 98}, {1.5, .25, 64}, {2, .25, 65},
                     {2.5, .25, 67}, {3, .25, 64}, {3.5, .25, 60}};
    audit.project.midiClips.push_back({juce::Uuid{}, audit.project.tracks[1].id, "Melody", 0, 4, phrase});
    audit.project.range = {0, 1};
    for (size_t i = 0; i < colourPalettes.size(); ++i)
    {
        audit.scheme = AppPreferences::colourSchemeNames[i];
        if (output.getChildFile(audit.scheme).createDirectory().failed()) return false;
        editor->useColourScheme(static_cast<AppPreferences::ColourScheme>(i));
        const auto begin = audit.captured;
        for (auto run : {captureMidi, captureAudio, captureProjects, captureTracks, captureUpdates,
                         captureRandomizer, captureCleanup, captureLauncherReview})
        {
            run(audit);
            log->flush();
        }
        std::fprintf(stderr, "%s: %d renders, %d total errors\n", audit.scheme.toRawUTF8(),
                     audit.captured - begin, audit.errors);
    }
    return audit.errors == 0 && audit.captured > 0;
}
}
