#pragma once

#include "ProjectRateChoice.h"
#include "WavDepthChoice.h"
#include "RenderQueuePreset.h"
#include "../Shared/UserWorkspace.h"

namespace studio
{
class RenderQueueView final : public juce::Component
{
    using Grid = SettingsPanel;

    struct Row
    {
        juce::Label name;
        juce::ToggleButton mix, stems;
        juce::TextButton selectTracks;
        Session::RenderQueueItem item;
    };

    class TrackPicker final : public juce::Component
    {
    public:
        TrackPicker(const std::vector<Track>& tracks, std::span<const juce::Uuid> initial)
        {
            panel.addAndMakeVisible(scroll);
            addAndMakeVisible(panel);
            scroll.setViewedComponent(&body, false);
            scroll.setScrollBarsShown(true, false);
            for (const auto& track : tracks)
            {
                auto* check = choices.add(new juce::ToggleButton(track.name));
                check->setTitle(track.name);
                check->setColour(juce::ToggleButton::textColourId, text);
                check->setColour(juce::ToggleButton::tickColourId, accent);
                check->setToggleState(initial.empty() || std::find(initial.begin(), initial.end(), track.id) != initial.end(),
                                      juce::dontSendNotification);
                check->onClick = [this] {
                    keep.setEnabled(std::any_of(choices.begin(), choices.end(), [](auto* row) { return row->getToggleState(); }));
                };
                ids.push_back(track.id);
                body.addAndMakeVisible(*check);
            }
            styleButton(keep);
            addAndMakeVisible(keep);
            keep.onClick = [this] {
                std::vector<juce::Uuid> idsToKeep;
                for (int i = 0; i < choices.size(); ++i)
                    if (choices[i]->getToggleState()) idsToKeep.push_back(ids[static_cast<size_t>(i)]);
                if (idsToKeep.empty()) return;
                if (idsToKeep.size() == ids.size()) idsToKeep.clear();
                if (onSelection) onSelection(std::move(idsToKeep));
                if (auto* callout = findParentComponentOfClass<juce::CallOutBox>()) callout->dismiss();
            };
            setSize(320, Grid::heightForRows(std::clamp(choices.size(), 1, 8)) + Grid::padding + settingsFooterHeight);
        }

        void resized() override
        {
            auto area = getLocalBounds();
            keep.setBounds(area.removeFromBottom(settingsFooterHeight).removeFromRight(settingsButtonWidth));
            panel.setBounds(area.withTrimmedBottom(Grid::padding));
            const auto height = std::max(0, choices.size() * (Grid::rowHeight + Grid::padding) - Grid::padding);
            layoutSettingsScroll(scroll, body, panel.contentBounds(), height);
            auto rows = body.getLocalBounds();
            for (auto* choice : choices) choice->setBounds(Grid::nextRow(rows));
        }

        std::function<void(std::vector<juce::Uuid>)> onSelection;

    private:
        Grid panel {"Render tracks"};
        juce::Component body;
        juce::Viewport scroll;
        juce::OwnedArray<juce::ToggleButton> choices;
        std::vector<juce::Uuid> ids;
        juce::TextButton keep {tr("OK")};
    };

public:
#if defined(UDAW_ENABLE_TESTS)
    using TestTrackPicker = TrackPicker;
#endif
    RenderQueueView(const Arrangement& project, int defaultRate)
    {
        for (const auto& track : project.tracks)
            if (!track.isGroup) sources.push_back(track);
        styleSettingsTabs(tabs);
        tabs.addTab(tr("Jobs"), panel, &page, false);
        tabs.addTab(tr("Delivery"), panel, &delivery, false);
        addAndMakeVisible(tabs);
        prepareRateChoice(rate, "Sample rate", defaultRate);
        prepareWavDepthChoice(bits, "Bit depth", 24);
        Grid::styleLabel(rateLabel, "Sample rate");
        Grid::styleLabel(bitsLabel, "Bit depth");
        Grid::styleLabel(presetLabel, "Queue preset");
        for (auto* button : {&load, &save}) styleButton(*button);
        load.onClick = [this] { choosePreset(false); };
        save.onClick = [this] { choosePreset(true); };
        for (auto* control : std::array<juce::Component*, 7>{&rateLabel, &rate, &bitsLabel, &bits, &presetLabel, &load, &save})
            encoding.addAndMakeVisible(*control);
        page.addAndMakeVisible(encoding);
        page.addAndMakeVisible(jobs);

        Grid::styleLabel(sourceLabel, "Export range");
        Grid::styleLabel(mixLabel, "Mix");
        Grid::styleLabel(stemsLabel, "Stems");
        for (auto* label : {&sourceLabel, &mixLabel, &stemsLabel}) jobs.addAndMakeVisible(*label);
        mixLabel.setJustificationType(juce::Justification::centred);
        stemsLabel.setJustificationType(juce::Justification::centred);
        scroll.setViewedComponent(&body, false);
        scroll.setScrollBarsShown(true, false);
        jobs.addAndMakeVisible(scroll);
        add(tr("Whole project"), {});
        if (project.range.valid()) add(tr("Ruler selection"), project.range);
        for (const auto& marker : project.markers)
            if (marker.end && TimeRange{marker.time, *marker.end}.valid())
                add(marker.name.isNotEmpty() ? marker.name : tr("Section"), {marker.time, *marker.end});
        rows.front()->mix.setToggleState(true, juce::dontSendNotification);
        configureChecks();

        page.layout = [this](juce::Rectangle<int> area) {
            encoding.setBounds(area.removeFromTop(Grid::heightForRows(3)));
            auto settings = encoding.contentBounds();
            rate.setBounds(Grid::fieldBounds(Grid::nextRow(settings), rateLabel));
            bits.setBounds(Grid::fieldBounds(Grid::nextRow(settings), bitsLabel));
            auto preset = Grid::fieldBounds(Grid::nextRow(settings), presetLabel);
            load.setBounds(preset.removeFromLeft(118));
            preset.removeFromLeft(Grid::padding);
            save.setBounds(preset.removeFromLeft(118));
            area.removeFromTop(Grid::padding);
            jobs.setBounds(area);
            auto list = jobs.contentBounds();
            auto header = Grid::nextRow(list);
            const auto height = static_cast<int>(rows.size()) * (Grid::rowHeight + Grid::padding) - Grid::padding;
            if (height > list.getHeight()) header.removeFromRight(scroll.getScrollBarThickness());
            header.removeFromRight(tracksColumn);
            stemsLabel.setBounds(header.removeFromRight(column));
            mixLabel.setBounds(header.removeFromRight(column));
            sourceLabel.setBounds(header);
            layoutSettingsScroll(scroll, body, list, height);
            auto bounds = body.getLocalBounds();
            for (const auto& row : rows)
            {
                auto line = Grid::nextRow(bounds);
                row->selectTracks.setBounds(line.removeFromRight(tracksColumn).withTrimmedLeft(Grid::padding));
                row->stems.setBounds(line.removeFromRight(column).withSizeKeepingCentre(24, Grid::rowHeight));
                row->mix.setBounds(line.removeFromRight(column).withSizeKeepingCentre(24, Grid::rowHeight));
                row->name.setBounds(line);
            }
        };
        for (auto* button : {&cancel, &render})
        {
            styleButton(*button);
            addAndMakeVisible(*button);
        }
        render.setColour(juce::TextButton::buttonColourId, interfaceColours.active);
        cancel.onClick = [this] { close(); };
        render.onClick = [this] {
            auto preset = current();
            if (preset.jobs.empty() || !onStart) return;
            onStart(std::move(preset));
            close();
        };
        status.setColour(juce::Label::textColourId, secondary);
        addAndMakeVisible(status);
        setSize(688, settingsDialogHeight(tabs, Grid::heightForRows(3) + Grid::padding + Grid::heightForRows(7)));
    }

    void paint(juce::Graphics& g) override { g.fillAll(panel); }
    void resized() override
    {
        auto area = getLocalBounds().reduced(Grid::padding);
        const auto footer = area.removeFromBottom(settingsFooterHeight);
        layoutSettingsFooter(footer, cancel, render);
        status.setBounds(footer.withTrimmedRight(2 * (settingsButtonWidth + Grid::padding)));
        tabs.setBounds(area.withTrimmedBottom(Grid::padding));
    }

#if defined(UDAW_ENABLE_TESTS)
    static bool testDuplicatePresetJobs()
    {
        Arrangement project;
        RenderQueueView view(project, 48000);
        const TimeRange range {0, 2};
        view.add("Verse", range);
        view.add("Verse", range);
        const RenderQueuePreset preset {48000, 24, {}, {{"Verse", range, true, false}, {"Verse", range, false, true}}};
        const juce::TemporaryFile file(".udaw-render");
        if (!preset.save(file.getFile())) return false;
        const auto loaded = RenderQueuePreset::load(file.getFile());
        if (!loaded) return false;
        view.fillPreset(*loaded);
        const auto jobs = view.current().jobs;
        return jobs.size() == 2 && jobs[0].mix && !jobs[0].stems && !jobs[1].mix && jobs[1].stems;
    }
#endif

    std::function<void(RenderQueuePreset)> onStart;

private:
    void configureChecks()
    {
        delivery.addAndMakeVisible(checks);
        setUiCaption(measure, "Measure loudness and true peak");
        measure.setToggleState(true, juce::dontSendNotification);
        measure.setColour(juce::ToggleButton::textColourId, text);
        measure.setColour(juce::ToggleButton::tickColourId, accent);
        checks.addAndMakeVisible(measure);
        for (auto* fader : {&target, &ceiling})
        {
            fader->setLookAndFeel(&faderLook);
            fader->setSliderStyle(juce::Slider::LinearHorizontal);
            fader->setTextBoxStyle(juce::Slider::TextBoxRight, false, 80, Grid::rowHeight);
            fader->setColour(juce::Slider::textBoxTextColourId, text);
            fader->setColour(juce::Slider::textBoxBackgroundColourId, background);
            fader->setColour(juce::Slider::textBoxOutlineColourId, grid);
            checks.addAndMakeVisible(*fader);
        }
        Grid::styleLabel(targetLabel, "Loudness target (LUFS)");
        Grid::styleLabel(ceilingLabel, "True peak limit (dBTP)");
        setUiTitle(target, "Loudness target (LUFS)");
        setUiTitle(ceiling, "True peak limit (dBTP)");
        target.setRange(-40, 0, 0.1);
        ceiling.setRange(-12, 0, 0.1);
        target.setValue(-14, juce::dontSendNotification);
        ceiling.setValue(-1, juce::dontSendNotification);
        checks.addAndMakeVisible(targetLabel);
        checks.addAndMakeVisible(ceilingLabel);
        measure.onClick = [this] { updateChecks(); };
        delivery.layout = [this](juce::Rectangle<int> area) {
            checks.setBounds(area.removeFromTop(Grid::heightForRows(3)));
            auto fields = checks.contentBounds();
            measure.setBounds(Grid::nextRow(fields));
            target.setBounds(Grid::fieldBounds(Grid::nextRow(fields), targetLabel));
            ceiling.setBounds(Grid::fieldBounds(Grid::nextRow(fields), ceilingLabel));
        };
    }

    void updateChecks()
    {
        target.setEnabled(measure.getToggleState());
        ceiling.setEnabled(measure.getToggleState());
    }

    RenderQueuePreset current() const
    {
        RenderQueuePreset preset {selectedRate(rate), bits.getSelectedId(), {measure.getToggleState(), target.getValue(), ceiling.getValue()}};
        for (const auto& row : rows)
        {
            auto item = row->item;
            item.mix = row->mix.getToggleState();
            item.stems = row->stems.getToggleState();
            if (item.mix || item.stems) preset.jobs.push_back(std::move(item));
        }
        return preset;
    }

    void fillPreset(const RenderQueuePreset& preset)
    {
        for (const auto& job : preset.jobs)
            for (const auto& id : job.tracks)
                if (std::none_of(sources.begin(), sources.end(), [&](const Track& track) { return track.id == id; }))
                {
                    status.setText(tr("A selected render track is unavailable."), juce::dontSendNotification);
                    return;
                }
        for (auto& row : rows)
        {
            row->mix.setToggleState(false, juce::dontSendNotification);
            row->stems.setToggleState(false, juce::dontSendNotification);
            row->item.tracks.clear();
            trackButton(*row);
        }
        for (const auto& job : preset.jobs)
        {
            auto row = std::find_if(rows.begin(), rows.end(), [&](const auto& existing) {
                return !existing->mix.getToggleState() && !existing->stems.getToggleState() &&
                       existing->item.range == job.range && existing->item.name == job.name;
            });
            if (row == rows.end())
            {
                add(job.name, job.range);
                row = std::prev(rows.end());
            }
            (*row)->item = job;
            (*row)->mix.setToggleState(job.mix, juce::dontSendNotification);
            (*row)->stems.setToggleState(job.stems, juce::dontSendNotification);
            trackButton(**row);
        }
        rate.setSelectedId(preset.rate, juce::dontSendNotification);
        bits.setSelectedId(preset.bits, juce::dontSendNotification);
        measure.setToggleState(preset.checks.enabled, juce::dontSendNotification);
        target.setValue(preset.checks.loudness, juce::dontSendNotification);
        ceiling.setValue(preset.checks.peak, juce::dontSendNotification);
        updateChecks();
        updateButtons();
        page.resized();
        status.setText(tr("Render preset loaded."), juce::dontSendNotification);
    }

    void choosePreset(bool writing)
    {
        if (chooser) return;
        using Browser = juce::FileBrowserComponent;
        auto initial = userWorkspace::folder(userWorkspace::renderPresets);
        if (writing) initial = initial.getChildFile("uDAW Render.udaw-render");
        chooser = std::make_unique<juce::FileChooser>(tr(writing ? "Save render preset" : "Load render preset"), initial, "*.udaw-render");
        chooser->launchAsync((writing ? Browser::saveMode | Browser::warnAboutOverwriting : Browser::openMode) | Browser::canSelectFiles,
            [safe = juce::Component::SafePointer<RenderQueueView>(this), writing](const juce::FileChooser& dialog) {
                const auto file = dialog.getResult();
                juce::MessageManager::callAsync([safe, writing, file] {
                    auto* self = safe.getComponent();
                    if (!self) return;
                    self->chooser.reset();
                    if (file == juce::File{}) return;
                    if (writing)
                    {
                        const auto ok = file.hasFileExtension(".udaw-render") && self->current().save(file);
                        self->status.setText(tr(ok ? "Render preset saved." : "Could not save the render preset."), juce::dontSendNotification);
                    }
                    else if (const auto preset = RenderQueuePreset::load(file)) self->fillPreset(*preset);
                    else self->status.setText(tr("Could not load the render preset."), juce::dontSendNotification);
                });
            });
    }

    void updateButtons()
    {
        const auto any = std::any_of(rows.begin(), rows.end(), [](const auto& row) {
            return row->mix.getToggleState() || row->stems.getToggleState();
        });
        render.setEnabled(any);
        save.setEnabled(any);
    }

    void trackButton(Row& row)
    {
        row.selectTracks.setButtonText(row.item.tracks.empty() ? tr("All tracks") :
            trf("{0} selected", {juce::String(static_cast<int>(row.item.tracks.size()))}));
    }

    void add(const juce::String& name, TimeRange range)
    {
        auto row = std::make_unique<Row>();
        row->item = {name, range};
        Grid::styleLabel(row->name, {});
        row->name.setText(name, juce::dontSendNotification);
        row->name.setTooltip(name);
        row->mix.setTitle(name + " / " + tr("Mix"));
        row->stems.setTitle(name + " / " + tr("Stems"));
        for (auto* check : {&row->mix, &row->stems})
        {
            check->setColour(juce::ToggleButton::tickColourId, accent);
            check->setTooltip(check->getTitle());
            check->onClick = [this] { updateButtons(); };
            body.addAndMakeVisible(*check);
        }
        body.addAndMakeVisible(row->name);
        styleButton(row->selectTracks);
        setUiTitle(row->selectTracks, "Render tracks");
        setUiTooltip(row->selectTracks, "Choose the tracks to include in this render job.");
        row->selectTracks.setEnabled(!sources.empty());
        trackButton(*row);
        row->selectTracks.onClick = [this, entry = row.get()] {
            auto picker = std::make_unique<TrackPicker>(sources, entry->item.tracks);
            picker->onSelection = [safe = juce::Component::SafePointer<RenderQueueView>(this), entry](std::vector<juce::Uuid> tracks) {
                if (auto* owner = safe.getComponent())
                {
                    entry->item.tracks = std::move(tracks);
                    owner->trackButton(*entry);
                }
            };
            juce::CallOutBox::launchAsynchronously(std::move(picker), entry->selectTracks.getScreenBounds(), nullptr);
        };
        body.addAndMakeVisible(row->selectTracks);
        rows.push_back(std::move(row));
    }

    void close()
    {
        if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>()) dialog->exitModalState(0);
    }

    static constexpr int column = 84, tracksColumn = 132;
    SettingsPage page {"Render queue", "Choose the mixes and stems to export as WAV files.", TrackBadge::waveform, 4};
    SettingsPage delivery {"Delivery checks", "Measure the exported audio against your delivery targets.", TrackBadge::speaker, 4};
    Grid encoding {"Audio format"}, jobs {"Render jobs"}, checks {"Loudness and true peak"};
    juce::Label rateLabel, bitsLabel, presetLabel, sourceLabel, mixLabel, stemsLabel, targetLabel, ceilingLabel, status;
    juce::ComboBox rate, bits;
    juce::Component body;
    juce::Viewport scroll;
    std::vector<Track> sources;
    std::vector<std::unique_ptr<Row>> rows;
    juce::ToggleButton measure;
    FaderLook faderLook;
    ValueHintSlider target, ceiling;
    juce::TextButton load {tr("Load preset")}, save {tr("Save preset")};
    juce::TextButton cancel {tr("Cancel")}, render {tr("Render")};
    juce::TabbedComponent tabs {juce::TabbedButtonBar::TabsAtTop};
    std::unique_ptr<juce::FileChooser> chooser;
};
}
