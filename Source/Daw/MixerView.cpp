#include "MixerView.h"

namespace studio
{
MixerView::MixerView()
{
    viewport.setViewedComponent(&rows, false);
    viewport.setScrollBarsShown(true, true);
    viewport.addMouseListener(this, false);
    rows.addMouseListener(this, false);
    lookAndFeelChanged();
    addAndMakeVisible(viewport);
    masterEq.setVisible(false);
    masterEq.addMouseListener(this, true);
    masterEq.setCloseAction([this] {
        setMasterEqualizerOpen(false);
        focusChannel(-1);
        if (widthsChanged) widthsChanged();
    });
    masterEq.changed = [this](const GraphicEq& eq, bool undoable) {
        if (equalizerChanged) equalizerChanged(std::nullopt, eq, undoable);
    };
    setSize(760, preferredHeight);
}

void MixerView::showFaders(int index, const MixSettings& mix)
{
    if (strips.empty()) return;
    if (index == -1) strips.back()->showFaders(mix);
    else if (juce::isPositiveAndBelow(index, static_cast<int>(strips.size()) - 1))
        strips[static_cast<size_t>(index)]->showFaders(mix);
}

void MixerView::update(const Arrangement& project, bool taking, std::optional<int> selected, bool faderWrite)
{
    const bool rebuilt = strips.size() != project.tracks.size() + 1;
    if (rebuilt)
    {
        strips.clear();
        for (size_t i = 0; i <= project.tracks.size(); ++i)
        {
            const auto index = i == project.tracks.size() ? -1 : static_cast<int>(i);
            auto strip = std::make_unique<Strip>(index);
            strip->changed = [this, index](const MixSettings& mix, bool undoable) {
                if (changed) changed(index, mix, undoable);
            };
            if (adjusted)
                strip->adjusted = [this, index](MixSettings::Fader field, float value, bool first) {
                    adjusted(index, field, value, first);
                };
            strip->writeGain = [this, index](float gain, bool first) {
                return writeGain && writeGain(index, gain, first);
            };
            strip->settings = [this, index] { if (settings) settings(index); };
            strip->equalizer = [this, index] { if (openEqualizer) openEqualizer(index); };
            strip->contextMenu = [this, index] { if (contextMenu) contextMenu(index); };
            strip->changeWidth = [this, index](bool compact) { setStripWidth(index, compact); };
            strip->selected = [this, index] {
                const juce::ScopedValueSetter source(selectingFromMixer, true);
                if (channelSelected) channelSelected(index);
            };
            rows.addAndMakeVisible(*strip);
            strips.push_back(std::move(strip));
        }
    }
    bool trackOrderChanged = false;
    for (size_t i = 0; i < project.tracks.size(); ++i)
    {
        const auto& track = project.tracks[i];
        trackOrderChanged |= strips[i]->trackId() != track.id;
        strips[i]->update(track, taking, selected == static_cast<int>(i), faderWrite,
                          vcaMembership(project.vcaGroups, track.id));
        if (auto found = trackEqualizers.find(track.id); found != trackEqualizers.end())
        {
            found->second->update(track.name + " EQ", track.mix, !taking && !track.frozen);
            found->second->setSelected(selected == static_cast<int>(i));
        }
    }
    const auto removedEqualizer = std::erase_if(trackEqualizers, [&project](const auto& entry) {
        return std::none_of(project.tracks.begin(), project.tracks.end(), [&](const Track& track) { return track.id == entry.first; });
    });
    strips.back()->update(project.master, taking, selected == -1);
    applyStripWidths(rebuilt || trackOrderChanged || removedEqualizer > 0);
    masterEq.setSelected(selected == -1);
    if (masterEq.isVisible())
        masterEq.update("Master EQ", project.master.mix, !taking);
    const bool selectionChanged = std::exchange(selection, selected) != selected;
    if ((rebuilt || selectionChanged) && selected && !selectingFromMixer)
        revealStrip(*selected);
}

bool MixerView::allStripsCompact(bool compact) const
{
    return std::all_of(strips.begin(), strips.end(), [compact](const auto& strip) { return strip->isCompact() == compact; });
}

void MixerView::setAllStripWidths(bool compact)
{
    compactTracks.clear();
    compactMaster = compact;
    if (compact)
        for (size_t i = 0; i + 1 < strips.size(); ++i)
            compactTracks.insert(strips[i]->trackId());
    if (applyStripWidths())
    {
        if (selection) revealStrip(*selection);
        if (widthsChanged) widthsChanged();
    }
}

bool MixerView::isStripCompact(int index) const
{
    return index == -1 ? compactMaster : juce::isPositiveAndBelow(index, static_cast<int>(strips.size()) - 1) &&
        compactTracks.contains(strips[static_cast<size_t>(index)]->trackId());
}

void MixerView::setStripWidth(int index, bool compact)
{
    if (index < 0)
        compactMaster = compact;
    else if (juce::isPositiveAndBelow(index, static_cast<int>(strips.size()) - 1))
    {
        const auto& id = strips[static_cast<size_t>(index)]->trackId();
        if (compact) compactTracks.insert(id);
        else compactTracks.erase(id);
    }
    if (applyStripWidths())
    {
        revealStrip(index);
        if (widthsChanged) widthsChanged();
    }
}

void MixerView::restoreLayout(const ProjectView& view)
{
    compactTracks.clear();
    for (const auto& track : view.compactMixerTracks)
        compactTracks.insert(juce::Uuid(track));
    compactMaster = view.compactMixerMaster;
    trackEqualizers.clear();
    for (const auto& track : view.mixerTrackEqualizers)
    {
        const juce::Uuid id(track);
        if (!trackEqualizers.contains(id))
            addTrackEqualizer(id);
    }
    resized();
}

void MixerView::saveLayout(ProjectView& view, std::span<const juce::Uuid> tracks) const
{
    view.compactMixerTracks.clear();
    view.mixerTrackEqualizers.clear();
    for (const auto& id : tracks)
    {
        if (compactTracks.contains(id))
            view.compactMixerTracks.push_back(id.toString());
        if (trackEqualizers.contains(id))
            view.mixerTrackEqualizers.push_back(id.toString());
    }
    view.compactMixerMaster = compactMaster;
}

bool MixerView::hasAlignedButtons() const
{
    return !strips.empty() && strips.front()->getX() == 0 &&
        viewport.getX() - smallTrackFrameWidth == viewportInset && viewport.getY() - smallTrackFrameWidth == viewportInset &&
        getHeight() - viewport.getBottom() == viewportInset && getWidth() - viewport.getRight() == viewportInset &&
        std::all_of(strips.begin(), strips.end(), [this](const auto& strip) {
            return strip->getWidth() == widthOf(*strip) && strip->getHeight() == rows.getHeight() && strip->hasAlignedButtons();
    });
}

int MixerView::channelStripHeight() const
{
    return isVisible() && !strips.empty() ? strips.back()->getHeight() : preferredHeight - smallTrackFrameWidth - 2 * viewportInset;
}

void MixerView::toggleTrackEqualizer(int index, const Track& track)
{
    if (trackEqualizers.erase(track.id) == 0)
    {
        auto& equalizer = addTrackEqualizer(track.id);
        equalizer.update(track.name + " EQ", track.mix, !track.frozen);
        equalizer.setSelected(selection == index);
    }
    resized();
    revealStrip(index);
}

void MixerView::setMasterEqualizerOpen(bool open)
{
    if (masterEq.isVisible() == open)
        return;
    if (open)
        rows.addAndMakeVisible(masterEq);
    else
    {
        masterEq.setSpectrum({});
        masterEq.setVisible(false);
        rows.removeChildComponent(&masterEq);
    }
    resized();
    revealMasterEqualizer();
}

void MixerView::revealMasterEqualizer()
{
    if (isVisible() && masterEq.isVisible())
        viewport.setViewPosition(std::max(0, rows.getWidth() - viewport.getViewWidth()), 0);
}

void MixerView::updateMeters(const Meters& meters)
{
    if (strips.size() != meters.tracks.size() + 1)
        return;
    const auto now = juce::Time::getMillisecondCounterHiRes();
    const auto visible = viewport.getViewArea();
    for (size_t i = 0; i < strips.size(); ++i)
        if (visible.intersects(strips[i]->getBounds()))
            strips[i]->setLevels(i < meters.tracks.size() ? meters.tracks[i] : meters.master, now);
}

bool MixerView::showKeyboardMenu()
{
    if (!contextMenu || !hasKeyboardFocus(true)) return false;
    for (const auto& strip : strips)
        if (strip->hasKeyboardFocus(true) && strip->contextMenu)
        {
            strip->contextMenu();
            return true;
        }
    contextMenu(backgroundChannel);
    return true;
}

void MixerView::mouseDown(const juce::MouseEvent& event)
{
    // Resolve the current strip by identity. EQ panels survive track reorders.
    for (size_t i = 0; i < strips.size(); ++i)
    {
        const auto* eq = equalizerFor(*strips[i]);
        if (!eq || (event.eventComponent != eq && !eq->isParentOf(event.eventComponent))) continue;
        const juce::ScopedValueSetter source(selectingFromMixer, true);
        if (channelSelected) channelSelected(i + 1 == strips.size() ? -1 : static_cast<int>(i));
        return;
    }
    if (event.mods.isPopupMenu() && contextMenu)
        contextMenu(backgroundChannel);
}

void MixerView::lookAndFeelChanged()
{
    for (auto* bar : {&viewport.getVerticalScrollBar(), &viewport.getHorizontalScrollBar()})
    {
        bar->setColour(juce::ScrollBar::backgroundColourId, background.darker(0.15f));
        bar->setColour(juce::ScrollBar::thumbColourId, grid.brighter(0.55f));
    }
}

void MixerView::resized()
{
    // The top and left dividers are painted inside the mixer bounds.
    viewport.setBounds(getLocalBounds().withTrimmedLeft(smallTrackFrameWidth)
                                      .withTrimmedTop(smallTrackFrameWidth).reduced(viewportInset));
    const auto scrollbar = viewport.getScrollBarThickness();
    const auto equalizerWidth = [this, scrollbar](const Strip& strip) {
        return std::clamp(viewport.getWidth() - widthOf(strip) - stripGap - scrollbar,
                          EqualizerView::minimumWidth, EqualizerView::preferredWidth);
    };
    auto contentWidth = strips.empty() ? 0 : (static_cast<int>(strips.size()) - 1) * stripGap;
    for (const auto& strip : strips)
    {
        contentWidth += widthOf(*strip);
        if (equalizerFor(*strip)) contentWidth += stripGap + equalizerWidth(*strip);
    }
    const auto availableWidth = viewport.getWidth() - (viewport.getHeight() < minimumStripHeight ? scrollbar : 0);
    const auto height = viewport.getHeight() - (contentWidth > availableWidth ? scrollbar : 0);
    rows.setSize(contentWidth, std::max(minimumStripHeight, height));
    rows.equalizerLinks.clear();
    auto bounds = rows.getLocalBounds();
    for (auto& strip : strips)
    {
        strip->setBounds(bounds.removeFromLeft(widthOf(*strip)));
        auto* equalizer = equalizerFor(*strip);
        strip->setEqualizerOpen(equalizer != nullptr);
        if (equalizer)
        {
            bounds.removeFromLeft(stripGap);
            equalizer->setBounds(bounds.removeFromLeft(equalizerWidth(*strip)));
            constexpr int linkOverlap = 4, linkHeight = 26;
            rows.equalizerLinks.emplace_back(strip->getRight() - linkOverlap, strip->getBounds().getCentreY() - linkHeight / 2,
                                             stripGap + 2 * linkOverlap, linkHeight);
        }
        bounds.removeFromLeft(stripGap);
    }
    rows.repaint();
}

void MixerView::ChannelRow::paintOverChildren(juce::Graphics& g)
{
    for (const auto& bounds : equalizerLinks)
    {
        const auto link = bounds.toFloat().reduced(0.5f);
        g.setColour(panel.brighter(0.16f));
        g.fillRoundedRectangle(link, 2.0f);
        g.setColour(grid.interpolatedWith(accent, 0.4f));
        g.drawRoundedRectangle(link, 2.0f, 1.0f);

        const auto centre = link.getCentre();
        juce::Path chain;
        for (const auto offset : {-3.1f, 3.1f})
            chain.addRoundedRectangle(centre.x - 2.5f, centre.y + offset - 4.0f, 5.0f, 8.0f, 2.5f);
        g.setColour(secondary.interpolatedWith(accent, 0.36f));
        g.strokePath(chain, juce::PathStrokeType(1.1f));
    }
}

bool MixerView::applyStripWidths(bool forceLayout)
{
    bool layoutChanged = forceLayout;
    for (size_t i = 0; i < strips.size(); ++i)
        layoutChanged |= strips[i]->setCompact(i + 1 == strips.size() ? compactMaster : compactTracks.contains(strips[i]->trackId()));
    if (layoutChanged) resized();
    return layoutChanged;
}

void MixerView::revealStrip(int index)
{
    if (strips.empty()) return;
    const auto row = index < 0 ? strips.size() - 1 : static_cast<size_t>(index);
    if (row >= strips.size()) return;
    auto bounds = strips[row]->getBounds();
    if (const auto* equalizer = equalizerFor(*strips[row]))
        bounds = bounds.getUnion(equalizer->getBounds());
    const auto view = viewport.getViewArea();
    if (bounds.getWidth() > view.getWidth() || bounds.getX() < view.getX())
        viewport.setViewPosition(bounds.getX(), view.getY());
    else if (bounds.getRight() > view.getRight())
        viewport.setViewPosition(bounds.getRight() - view.getWidth(), view.getY());
}

EqualizerView& MixerView::addTrackEqualizer(const juce::Uuid& id)
{
    auto equalizer = std::make_unique<EqualizerView>();
    equalizer->addMouseListener(this, true);
    equalizer->setCloseAction([this, id] {
        trackEqualizers.erase(id);
        resized();
        const auto owner = std::find_if(strips.begin(), strips.end(), [&](const auto& strip) {
            return strip->trackId() == id;
        });
        if (owner != strips.end())
            focusChannel(static_cast<int>(owner - strips.begin()));
        if (widthsChanged) widthsChanged();
    });
    equalizer->changed = [this, id](const GraphicEq& eq, bool undoable) {
        if (equalizerChanged) equalizerChanged(id, eq, undoable);
    };
    rows.addAndMakeVisible(*equalizer);
    return *trackEqualizers.emplace(id, std::move(equalizer)).first->second;
}

void MixerView::focusChannel(int index)
{
    if (strips.empty()) return;
    if (channelSelected) channelSelected(index);
    revealStrip(index);
    strips[index < 0 ? strips.size() - 1 : static_cast<size_t>(index)]->focusFromEqualizer();
}

EqualizerView* MixerView::equalizerFor(const Strip& strip)
{
    if (&strip == strips.back().get())
        return masterEq.isVisible() ? &masterEq : nullptr;
    const auto found = trackEqualizers.find(strip.trackId());
    return found == trackEqualizers.end() ? nullptr : found->second.get();
}
}
