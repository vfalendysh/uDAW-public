#include "../../Editor/Editor.h"
#include "../../ClipTimingView.h"
#include "../../MidiEventListView.h"
#include "../../PitchDetailView.h"
#include "../../SelectionEffectsView.h"
#include "../../SongSectionsView.h"
#include "FindSettingsControl.h"

namespace studio::app
{
bool Editor::testEditingDialogLayouts()
{
    using Grid = SettingsPanel;
    constexpr auto pad = Grid::padding;
    constexpr auto row = Grid::rowHeight;
    const auto chrome = [&](juce::Component& form, const char* action, bool modal = true) {
        const auto* badge = findSettingsControl<TrackBadgeButton>(form);
        const auto* frame = findSettingsControl<SettingsPanel>(form);
        const auto* button = findSettingsControl<juce::TextButton>(form, action);
        const auto* cancel = findSettingsControl<juce::TextButton>(form, "Cancel");
        if (!badge || !frame || !button || !cancel || !button->isVisible() || cancel->isVisible() != modal)
            return false;
        const auto footer = juce::Rectangle<int>(form.getWidth() - pad - settingsButtonWidth,
            form.getHeight() - pad - settingsFooterHeight, settingsButtonWidth, settingsFooterHeight);
        const auto body = form.getLocalArea(frame, frame->getLocalBounds());
        return form.getLocalArea(badge, badge->getLocalBounds()) == juce::Rectangle<int>(pad, pad, trackBadgeSize, trackBadgeSize) &&
               body.getY() == pad + SettingsPage::headerHeight && body.getX() == pad &&
               body.getRight() == form.getWidth() - pad && body.getBottom() == footer.getY() - pad &&
               button->getBounds() == footer &&
               (!modal || cancel->getBounds() == footer.translated(-settingsButtonWidth - pad, 0));
    };
    const auto fieldRow = [&](const juce::Component* field, const juce::String& caption) {
        if (!field || field->getX() != Grid::labelWidth + pad || field->getHeight() != row)
            return false;
        for (const auto* child : field->getParentComponent()->getChildren())
            if (const auto* label = dynamic_cast<const juce::Label*>(child); label && label->getText() == caption)
                return label->getBounds() == juce::Rectangle<int>(0, field->getY(), Grid::labelWidth, row) &&
                       label->getBorderSize().getLeft() == Grid::checkboxInset;
        return false;
    };

    const auto source = std::make_shared<AudioSource>();
    source->rate = 48000;
    ClipTimingView timing({source, 0, 0, 1}, 48000);
    PitchDetailView pitch(true);
    SelectionEffectsView effects(pluginCatalog, 48000, true);
    if (!chrome(timing, "Apply") || !chrome(pitch, "Apply") || !chrome(effects, "Apply") ||
        !fieldRow(findSettingsControl<SettingsTextEditor>(timing, "Start position"), "Start position") ||
        !fieldRow(findSettingsControl<juce::Slider>(pitch, "Drift reduction (%)"), "Drift reduction (%)") ||
        !fieldRow(findSettingsControl<juce::Slider>(pitch, "Manual shift (cents)"), "Manual shift (cents)") ||
        !fieldRow(findSettingsControl<juce::ComboBox>(pitch, "Apply to"), "Apply to"))
        return false;
    const auto* process = findSettingsControl<juce::ComboBox>(effects, "Process");
    const auto* insert = findSettingsControl<juce::ComboBox>(effects, "Insert");
    const auto* edit = findSettingsControl<juce::TextButton>(effects, "Edit");
    const auto* up = findSettingsControl<TrackIcon>(effects, "Move up");
    const auto* down = findSettingsControl<TrackIcon>(effects, "Move down");
    const auto* remove = findSettingsControl<TrackIcon>(effects, "Remove");
    if (!fieldRow(process, "Process") || !fieldRow(insert, "Insert") || !edit || !up || !down || !remove ||
        insert->getY() - process->getBottom() != pad || process->getRight() != insert->getRight() ||
        down->getX() - up->getRight() != channelButtonGap || edit->getX() - remove->getRight() != pad ||
        edit->getHeight() != row || up->getBounds().getCentreY() != edit->getBounds().getCentreY())
        return false;
    auto* dry = findSettingsControl<juce::TextButton>(effects, "Preview dry");
    auto* stopPreview = findSettingsControl<juce::TextButton>(effects, "Stop preview");
    if (!dry || !stopPreview) return false;
    std::shared_ptr<std::atomic<bool>> cancellation;
    effects.onRender = [&](auto, auto, auto, auto cancelled) {
        cancellation = std::move(cancelled);
        return true;
    };
    dry->onClick();
    if (!cancellation || cancellation->load() || dry->isEnabled()) return false;
    stopPreview->onClick();
    if (!cancellation->load() || !dry->isEnabled()) return false;
    const auto firstCancellation = cancellation;
    dry->onClick();
    if (cancellation == firstCancellation || cancellation->load()) return false;

    MidiEventListView midi(MidiPattern{}, 0);
    SongSectionsView sections(Arrangement{});
    const auto listFits = [&](juce::Component& form, const char* action, bool modal, int preferredRows, const char* listAction) {
        const auto* list = findSettingsControl<juce::ListBox>(form);
        const auto* viewport = findSettingsControl<juce::Viewport>(form);
        const auto* button = findSettingsControl<juce::TextButton>(form, listAction);
        if (!list || !viewport || !button || list->getHeight() != preferredRows * row)
            return false;
        form.setSize(form.getWidth(), form.getHeight() - 3 * row);
        return chrome(form, action, modal) && list->getHeight() == (preferredRows - 3) * row &&
               viewport->getViewedComponent()->getHeight() == viewport->getHeight() &&
               button->getHeight() == row && button->getBottom() == viewport->getHeight();
    };
    return listFits(midi, "Apply", true, 6, "Add") && listFits(sections, "Close", false, 8, "Move later");
}

bool Editor::testChannelSettingsLayout(juce::Component& form, bool hasInput, bool looper)
{
    constexpr auto pad = SettingsPanel::padding;
    auto* tabs = findSettingsControl<juce::TabbedComponent>(form);
    const bool separateInput = hasInput && !looper;
    juce::StringArray tabNames {"General"};
    if (separateInput) tabNames.add("Recording Input");
    tabNames.add("Inserts");
    if (looper) tabNames.add("Behavior");
    if (!tabs || tabs->getTabNames() != tabNames || tabs->getCurrentTabIndex() != 0)
        return false;
    juce::Button* cancel = nullptr;
    juce::Button* apply = nullptr;
    for (auto* child : form.getChildren())
        if (auto* button = dynamic_cast<juce::Button*>(child))
        {
            if (button->getButtonText() == "Cancel") cancel = button;
            if (button->getButtonText() == "OK") apply = button;
        }
    if (!cancel || !apply || tabs->getX() != pad || tabs->getY() != pad || apply->getRight() != tabs->getRight() ||
        apply->getWidth() != settingsButtonWidth || cancel->getWidth() != settingsButtonWidth ||
        apply->getHeight() != settingsFooterHeight || cancel->getBounds().getBottom() != apply->getBottom() ||
        cancel->getY() != apply->getY() || apply->getX() - cancel->getRight() != pad ||
        apply->getY() - tabs->getBottom() != pad || form.getHeight() - apply->getBottom() != pad)
        return false;
    auto* general = tabs->getTabContentComponent(0);
    const auto insertsIndex = tabNames.indexOf("Inserts");
    auto* inserts = tabs->getTabContentComponent(insertsIndex);
    if (!general || !inserts)
        return false;
    const auto hasPageBadge = [&](juce::Component& page) {
        const auto* badge = findSettingsControl<TrackBadgeButton>(page);
        return badge && badge->getBounds() == juce::Rectangle<int>(pad, pad, trackBadgeSize, trackBadgeSize);
    };
    auto* strip = findSettingsControl<TrackHeader>(*general);
    auto* routing = findSettingsControl<SettingsPanel>(*general, "Routing and dynamics");
    auto* inputPage = separateInput ? tabs->getTabContentComponent(1) : general;
    if (!inputPage || (separateInput && findSettingsControl<SettingsPanel>(*general, "Recording input"))) return false;
    auto* input = findSettingsControl<SettingsPanel>(*inputPage, "Recording input");
    if (!hasPageBadge(*general) || !strip || !routing || (input != nullptr) != hasInput ||
        findSettingsControl<InsertList>(*general))
        return false;
    const auto hasScrollGutter = [](const juce::Component& group) {
        auto* scroll = group.findParentComponentOfClass<juce::Viewport>();
        if (!scroll) return false;
        const auto& bar = scroll->getVerticalScrollBar();
        const auto right = scroll->getLocalArea(&group, group.getLocalBounds()).getRight();
        const auto gap = (bar.isVisible() ? bar.getX() : scroll->getWidth()) - right;
        if (gap == (bar.isVisible() ? SettingsPanel::padding : 0)) return true;
        std::fprintf(stderr, "%s panel scrollbar gap %d px at viewport height %d.\n",
                     group.getTitle().toRawUTF8(), gap, scroll->getHeight());
        return false;
    };
    if (!hasScrollGutter(*strip->getParentComponent()) || !hasScrollGutter(*routing)) return false;
    const auto channelBottom = strip->getParentComponent()->getBottom();
    if (looper ? input->getY() - channelBottom != pad || routing->getY() - input->getBottom() != pad
              : routing->getY() - channelBottom != pad)
        return false;
    const auto rowHeight = SettingsPanel::rowHeight;
    const auto fieldStart = SettingsPanel::labelWidth + pad;
    const auto* gain = findSettingsControl<juce::Slider>(*general, hasInput ? "Gain" : "Master gain");
    const auto* tone = findSettingsControl<juce::Slider>(*general, "Tone");
    const auto* compression = findSettingsControl<juce::Slider>(*general, "Comp.");
    const auto* dynamicsShortcut = findSettingsControl<TrackIcon>(*strip, "Dynamics");
    const auto* balance = findSettingsControl<juce::Slider>(*general, hasInput ? "Pan" : "Master balance");
    const auto* mute = findSettingsControl<TrackIcon>(*general, "Mute");
    if (!gain || !tone || !compression || !dynamicsShortcut || !balance || !mute ||
        gain->getBounds() != juce::Rectangle<int>(fieldStart, 2 * (rowHeight + pad), strip->getWidth() - fieldStart - rowHeight - pad, rowHeight) ||
        tone->getY() - gain->getBottom() != rowHeight + 2 * pad ||
        compression->getY() - tone->getBottom() != rowHeight + 2 * pad ||
        dynamicsShortcut->getRight() != strip->getWidth() || dynamicsShortcut->getY() != compression->getY() ||
        dynamicsShortcut->getX() - compression->getRight() != pad || tone->getX() != gain->getX() ||
        mute->getBounds() != juce::Rectangle<int>(fieldStart, rowHeight + pad, rowHeight, rowHeight) ||
        balance->getWidth() != trackBadgeSize || balance->getHeight() != trackBadgeSize ||
        balance->getRight() <= mute->getRight() || balance->getY() != 0 ||
        balance->getSliderStyle() != juce::Slider::RotaryHorizontalVerticalDrag)
        return false;
    const auto rail = general->getLocalArea(gain, gain->getLocalBounds());
    for (const auto* caption : {hasInput ? "Gain" : "Master gain", "Tone", "Reverb", "Comp.",
                                hasInput ? "Reverb send" : "Reverb return", hasInput ? "Delay send" : "Delay return"})
    {
        auto* slider = findSettingsControl<juce::Slider>(*general, caption);
        if (!slider || slider->getTextBoxPosition() != juce::Slider::TextBoxRight ||
            !slider->isTextBoxEditable() || slider->getWantsKeyboardFocus() != slider->isEnabled() ||
            slider->getValueFromText(slider->getTextFromValue(slider->getInterval())) != slider->getInterval())
        {
            std::fprintf(stderr, "Channel settings value entry failed for %s. Present %d, editable %d, keyboard %d.\n",
                         caption, slider != nullptr, slider && slider->isTextBoxEditable(), slider && slider->getWantsKeyboardFocus());
            return false;
        }
        const auto bounds = general->getLocalArea(slider, slider->getLocalBounds());
        if (bounds.getX() != rail.getX() || bounds.getRight() != rail.getRight() ||
            slider->getPositionOfValue(slider->getMaximum()) != gain->getPositionOfValue(gain->getMaximum()))
        {
            std::fprintf(stderr, "Channel settings %s spans %d to %d with end %.1f. Gain spans %d to %d with end %.1f.\n",
                         caption, bounds.getX(), bounds.getRight(), slider->getPositionOfValue(slider->getMaximum()),
                         rail.getX(), rail.getRight(), gain->getPositionOfValue(gain->getMaximum()));
            return false;
        }
    }
    if (input)
    {
        if (separateInput)
        {
            tabs->setCurrentTabIndex(1);
            if (!hasPageBadge(*inputPage) || input->getY() != 0 ||
                inputPage->getLocalArea(input, input->getLocalBounds()).getX() != pad) return false;
        }
        if (!hasScrollGutter(*input)) return false;
        const auto* field = findSettingsControl<juce::ComboBox>(*input, "Recording mode");
        const auto* device = findSettingsControl<juce::ComboBox>(*input, "Input device");
        if (!field || !device ||
            field->getX() != SettingsPanel::labelWidth + 2 * pad || field->getRight() != input->getWidth() - pad ||
            field->getHeight() != SettingsPanel::rowHeight || device->getY() - field->getBottom() != pad)
            return false;
    }
    tabs->setCurrentTabIndex(insertsIndex);
    const auto* list = findSettingsControl<InsertList>(*inserts);
    const auto* frame = list ? dynamic_cast<SettingsPanel*>(list->getParentComponent()) : nullptr;
    auto ok = hasPageBadge(*inserts) && frame && list->isVisible() &&
                    frame->getX() == pad && frame->getRight() == inserts->getWidth() - pad &&
                    frame->getBottom() == inserts->getHeight() - pad &&
                    list->getX() == pad && list->getRight() == frame->getWidth() - pad &&
                    list->getBottom() == frame->getHeight() - pad && list->getRowHeight() == SettingsPanel::rowHeight;
    if (looper)
    {
        tabs->setCurrentTabIndex(2);
        auto* behavior = tabs->getTabContentComponent(2);
        const auto* options = behavior ? findSettingsControl<SettingsPanel>(*behavior, "Looper behavior") : nullptr;
        const auto* cleanup = behavior ? findSettingsControl<SettingsPanel>(*behavior, "Loop cleanup") : nullptr;
        ok = ok && options && hasPageBadge(*behavior) && hasScrollGutter(*options) &&
            behavior->getLocalArea(options, options->getLocalBounds()).getX() == pad &&
            options->getHeight() == SettingsPanel::heightForRows(2) && cleanup &&
            cleanup->getX() == options->getX() && cleanup->getWidth() == options->getWidth() &&
            cleanup->getY() - options->getBottom() == pad && cleanup->getHeight() == SettingsPanel::heightForRows(4) &&
            findSettingsControl<SettingsPanel>(*general, "Looper behavior") == nullptr;
    }
    tabs->setCurrentTabIndex(0);
    return ok;
}
}
