#pragma once

#include "PedalboardDescriptions.h"
#include "../../Shared/Ui/SettingsPanel.h"
#include "../../Shared/UserWorkspace.h"
#include "../../Shared/FavoriteIds.h"

namespace studio
{
class PedalboardLibrary final : public juce::Component
{
public:
    static constexpr int tileHeight = 134;
    static constexpr int scrollHeight = 8;
    static constexpr int height = SettingsPanel::rowHeight + SettingsPanel::padding + tileHeight + scrollHeight;
    static constexpr int ivoryHeight = height + 2 * SettingsPanel::padding;

    explicit PedalboardLibrary(juce::File favoritesFile = userWorkspace::root().getChildFile("Pedalboard Favorites.json"), bool ivoryStyle = false)
        : file(std::move(favoritesFile)), favorites(favoriteIds::read(file)), ivory(ivoryStyle)
    {
        setComponentID("pedal-library");
        scroll.setComponentID("pedal-library-viewport");
        scroll.setViewedComponent(&tiles, false);
        scroll.setScrollBarsShown(false, true, false, false);
        scroll.setScrollBarThickness(scrollHeight);
        addAndMakeVisible(scroll);
        search.setComponentID("pedal-library-search");
        setUiTitle(search, "Search pedals by name, sound, or inspiration");
        search.setTextToShowWhenEmpty(tr("Search pedals"), secondary);
        search.onTextChange = [this] { updateFilter(); };
        search.onEscapeKey = [this] { search.clear(); };
        addAndMakeVisible(search);
        setUiCaption(empty, "No matching pedals.");
        empty.setColour(juce::Label::textColourId, secondary);
        empty.setJustificationType(juce::Justification::centred);
        empty.setInterceptsMouseClicks(false, false);
        addChildComponent(empty);
        const auto tabEdge = ivory ? juce::Colour(0xff597063) : grid;
        const auto tabFill = ivory ? juce::Colour(0xff22382e) : panel;
        tabs.setColour(juce::TabbedButtonBar::tabTextColourId, ivory ? juce::Colour(0xffc4d8cb) : secondary);
        tabs.setColour(juce::TabbedButtonBar::frontTextColourId, ivory ? juce::Colour(0xffe6f2e9) : text);
        tabs.setColour(juce::TabbedButtonBar::tabOutlineColourId, tabEdge);
        tabs.setColour(juce::TabbedButtonBar::frontOutlineColourId, tabEdge);
        tabs.setComponentID("pedal-library-tabs");
        if (ivory)
        {
            search.setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xff13241c));
            search.setColour(juce::TextEditor::textColourId, juce::Colour(0xffe6f2e9));
            search.setColour(juce::TextEditor::outlineColourId, tabEdge);
        }
        for (size_t i = 0; i < folders.size(); ++i)
        {
            const auto folder = static_cast<Folder>(i);
            if (!ivory && folder == Folder::sweep) continue;
            const auto name = tr(ivory && folder == Folder::modulation ? "Chorus & vibrato" : folders[i]);
            tabFolders.push_back(folder);
            tabs.addTab(name, tabFill, -1);
            tabs.getTabButton(tabs.getNumTabs() - 1)->setTitle(name);
        }
        auto* favoriteTab = tabs.getTabButton(favoriteIndex());
        favoriteTab->setComponentID("pedal-favorites-tab");
        setUiTooltip(*favoriteTab, "Drop a pedal here to add it to Favorites.");
        tabs.onSelect = [this](int index) {
            selected = tabFolders[static_cast<size_t>(index)];
            if (showingFavorites()) favorites = favoriteIds::read(file);
            search.setText({}, false);
            updateFilter();
        };
        addAndMakeVisible(tabs);
    }

    void addPedal(PedalType type, juce::Component& pedal)
    {
        const auto folder = folderOf(type, ivory);
        auto description = pedal.getTitle() + " " + pedal.getDescription();
        if (const auto reference = pedalReference(type); reference.model)
            description += " " + withoutModelDashes(reference.model);
        const auto related = juce::String(relatedPedalSearchNames(type));
        if (related.isNotEmpty())
            description += " " + related + " " + withoutModelDashes(related);
        catalogue.push_back({type, folder, &pedal, std::move(description)});
        tiles.addChildComponent(pedal);
        pedal.setVisible(folder == selected);
    }

    void paint(juce::Graphics& graphics) override
    {
        if (!ivory) return;
        const auto bounds = getLocalBounds().toFloat();
        graphics.setColour(juce::Colour(0xff25352c));
        graphics.fillRoundedRectangle(bounds, SettingsPanel::instrumentFrameRadius);
        graphics.setColour(juce::Colour(0xff556257));
        graphics.drawRoundedRectangle(bounds.reduced(0.5f), SettingsPanel::instrumentFrameRadius, 1.0f);
    }

    void resized() override
    {
        auto body = getLocalBounds().reduced(ivory ? SettingsPanel::padding : 0);
        auto header = body.removeFromTop(SettingsPanel::rowHeight);
        search.setBounds(header.removeFromRight(std::min(230, header.getWidth() / 4)));
        header.removeFromRight(SettingsPanel::padding);
        tabs.setBounds(header);
        body.removeFromTop(SettingsPanel::padding);
        scroll.setBounds(body);
        empty.setBounds(body);
        layoutTiles();
    }

    bool showingFavorites() const { return selected == Folder::favorites; }
    bool isFavorite(PedalType type) const { return favorites.contains(static_cast<int>(type)); }

    bool isFavoriteDropPoint(juce::Point<int> point) const
    {
        return favoriteTabBounds().contains(point) || (showingFavorites() && scroll.getBounds().contains(point));
    }

    void highlightFavoriteDrop(bool highlight)
    {
        if (std::exchange(highlightingDrop, highlight) != highlight) repaint(favoriteTabBounds().expanded(2));
    }

    void paintOverChildren(juce::Graphics& graphics) override
    {
        if (!highlightingDrop) return;
        graphics.setColour(accent);
        graphics.drawRoundedRectangle(favoriteTabBounds().toFloat().reduced(1), 4, 2);
    }

    bool setFavorite(PedalType type, bool enabled, bool reveal = false)
    {
        if (!favoriteIds::set(file, "uDAW Pedalboard Favorites", favorites, static_cast<int>(type), enabled))
            return false;
        if (reveal && tabs.getCurrentTabIndex() != favoriteIndex()) tabs.setCurrentTabIndex(favoriteIndex());
        else
        {
            if (reveal) search.setText({}, false);
            updateFilter();
        }
        return true;
    }

    std::function<void()> onFilterChange;

private:
    enum class Folder { drive, distortion, dynamics, modulation, sweep, time, pitch, utility, favorites };
    static constexpr std::array folders {"Overdrive", "Distortion & fuzz", "Dynamics", "Modulation", "Sweep & tremolo",
                                         "Delay & reverb", "Pitch", "Utility", "Favorites"};
    static constexpr int tileWidth = 77;

    static Folder folderOf(PedalType type, bool splitModulation)
    {
        switch (type)
        {
            case PedalType::blues: case PedalType::super: case PedalType::overdrive: case PedalType::booster:
            case PedalType::transparentDrive: case PedalType::americanDrive: case PedalType::goldDrive: case PedalType::midDrive:
            case PedalType::twinDrive: case PedalType::spectrumDrive: case PedalType::openDrive: case PedalType::vintageBoost:
            case PedalType::glassforgeDrive: case PedalType::lowlineDrive: case PedalType::centerlineBoost: case PedalType::relayDrive:
            case PedalType::blendDrive: case PedalType::crunchLead: case PedalType::ironwoodPreamp: case PedalType::ivoryLift:
            case PedalType::parallelDrive: case PedalType::crimsonOverdrive:
                return Folder::drive;
            case PedalType::distortion: case PedalType::metal: case PedalType::fuzz: case PedalType::hyperFuzz:
            case PedalType::hardClip: case PedalType::filteredClip: case PedalType::sustainFuzz:
            case PedalType::diodeDrive: case PedalType::chainsaw: case PedalType::turboDrive:
            case PedalType::octaveFuzz: case PedalType::resonantDistortion:
            case PedalType::vintageFuzz: case PedalType::biasFuzz: case PedalType::loFi: case PedalType::amberSustain:
            case PedalType::goldCascade: case PedalType::radioCut: case PedalType::graniteDrive:
                return Folder::distortion;
            case PedalType::gate: case PedalType::compressor: case PedalType::swell:
            case PedalType::fetComp: case PedalType::keyedGate: case PedalType::bassLimit:
            case PedalType::tailguardGate: case PedalType::clearpathGate: case PedalType::hushGate:
            case PedalType::contourComp: return Folder::dynamics;
            case PedalType::chorus: case PedalType::stereoDetune: case PedalType::pitchVibrato: case PedalType::deepChorus:
            case PedalType::dimension: case PedalType::triChorus: case PedalType::bassChorus:
            case PedalType::midnightMotion: case PedalType::aquaChorus: case PedalType::tideChorus: return Folder::modulation;
            case PedalType::envelopeFilter: case PedalType::opticalTrem: case PedalType::wah: case PedalType::phaser:
            case PedalType::vibe: case PedalType::rotary: case PedalType::tremolo: case PedalType::flanger: case PedalType::railSweep:
            case PedalType::cabinetSpin: case PedalType::harmonicTremolo: case PedalType::slicer:
            case PedalType::filterMatrix: case PedalType::ringMod: case PedalType::violetSweep:
            case PedalType::prismFlange: case PedalType::cascadePhase: case PedalType::envelopeTremolo:
                return splitModulation ? Folder::sweep : Folder::modulation;
            case PedalType::delay: case PedalType::reverb: case PedalType::chordHold:
            case PedalType::tapeHeads: case PedalType::bucketEcho: case PedalType::touchEcho:
            case PedalType::dualDigital: case PedalType::warpDelay: case PedalType::glitchDelay:
            case PedalType::compactReverb: case PedalType::looper: case PedalType::breakwaterReverb: case PedalType::blueRelay:
            case PedalType::signalDelay: case PedalType::glimmerReverb:
                return Folder::time;
            case PedalType::harmonist: case PedalType::polyPitch: case PedalType::synth: case PedalType::squarefoldSynth:
            case PedalType::feedback: case PedalType::octaveMixer: case PedalType::overtone:
            case PedalType::keyHarmony: case PedalType::bassSynth: case PedalType::expressionPitch:
            case PedalType::dualPitch: case PedalType::pitchEcho: case PedalType::octaveOrgan: case PedalType::scaleHarmony: return Folder::pitch;
            case PedalType::tuner: case PedalType::equalizer: case PedalType::split: case PedalType::routeMix:
            case PedalType::acousticSim: case PedalType::bassDi: case PedalType::parametricEq: case PedalType::graphicEq:
            case PedalType::twinCabinet:
                return Folder::utility;
        }
        return Folder::utility;
    }

    int favoriteIndex() const { return tabs.getNumTabs() - 1; }

    juce::Rectangle<int> favoriteTabBounds() const
    {
        if (const auto* button = tabs.getTabButton(favoriteIndex()))
            return getLocalArea(button, button->getLocalBounds());
        return {};
    }

    static juce::String withoutModelDashes(const juce::String& text)
    {
        return text.removeCharacters(juce::String::fromUTF8("-‐‑–—"));
    }

    void updateFilter()
    {
        words = juce::StringArray::fromTokens(search.getText(), " \t\r\n", {});
        words.removeEmptyStrings();
        modelWords.clear();
        for (const auto& word : words) modelWords.add(withoutModelDashes(word));
        layoutTiles();
        scroll.setViewPosition(0, 0);
        if (onFilterChange) onFilterChange();
    }

    void layoutTiles()
    {
        auto x = 0;
        for (const auto& [type, folder, pedal, description] : catalogue)
        {
            const auto inFolder = showingFavorites() ? isFavorite(type) : folder == selected;
            auto matches = words.isEmpty() ? inFolder : true;
            for (int i = 0; matches && i < words.size(); ++i)
                matches = description.containsIgnoreCase(words[i]) ||
                          (modelWords[i] != words[i] && modelWords[i].isNotEmpty() &&
                           description.containsIgnoreCase(modelWords[i]));
            const auto visible = matches && (!showingFavorites() || inFolder);
            pedal->setVisible(visible);
            if (visible)
            {
                pedal->setBounds(x, 0, tileWidth, tileHeight);
                x += tileWidth;
            }
        }
        tiles.setSize(std::max(x, scroll.getWidth()), tileHeight);
        setUiCaption(empty, showingFavorites() && words.isEmpty()
                            ? "Drag pedals here to add them to Favorites." : "No matching pedals.");
        empty.setVisible(x == 0 && (showingFavorites() || !words.isEmpty()));
    }

    struct Item { PedalType type; Folder folder; juce::Component* pedal; juce::String description; };
    struct CategoryTabs final : juce::TabbedButtonBar
    {
        CategoryTabs() : juce::TabbedButtonBar(TabsAtTop) {}
        void currentTabChanged(int index, const juce::String&) override { if (index >= 0 && onSelect) onSelect(index); }
        std::function<void(int)> onSelect;
    };
    const juce::File file;
    juce::Array<int> favorites;
    const bool ivory;
    std::vector<Folder> tabFolders;
    bool highlightingDrop = false;
    std::vector<Item> catalogue;
    CategoryTabs tabs;
    SettingsTextEditor search;
    juce::Label empty;
    juce::StringArray words, modelWords;
    juce::Component tiles;
    juce::Viewport scroll;
    Folder selected = Folder::drive;
};
}
