#include "TransportControls.h"
#include "TimelineControls.h"
#include "../Inserts/GuitarPedalboard/GuitarPedalboardEditor.h"
#include "../Shared/Ui/PluginAbout.h"
#include "GuitarPatches.h"
#include <complex>
#include <cstdio>
#include <numeric>
#include <string_view>

namespace studio
{
struct PedalboardZoomTest
{
    static bool auditIvoryKnobs(GuitarPedalboardEditor& coast, const juce::File& folder)
    {
        constexpr auto faceWidth = GuitarPedalboardEditor::thumbnailWidth;
        constexpr auto faceHeight = GuitarPedalboardEditor::pedalBodyHeight;
        static constexpr std::array centres {29, 72, 115, 158};
        using KnobRows = std::array<juce::StringArray, centres.size()>;
        constexpr auto columnWidth = faceWidth - 22;
        juce::String report;
        report << "# Sound Meadow pedal knob audit\n\n"
               << "All " << static_cast<int>(GuitarPedalboard::pedalCount)
               << " pedals were laid out at the reference face size of " << faceWidth << " x " << faceHeight
               << " px. Coordinates are measured from the pedal's top-left corner before the board scales it. "
               << "Each cell lists the observed y center followed by the x centers of the rotary knobs on that row. "
               << "A dash indicates an empty row. Mode switches and faders are outside the rotary grid.\n\n"
               << "| Pedal | Row 1 | Row 2 | Row 3 | Row 4 | Notes |\n"
               << "| --- | --- | --- | --- | --- | --- |\n"
               << "| Standard grid | 29 | 72 | 115 | 158 | 43 px row pitch |\n";

        const auto fixture = [&](PedalType type, bool expanded = false) {
            auto pedal = std::make_unique<GuitarPedalboardEditor::PedalView>(coast,
                GuitarPedalboard::Slot{static_cast<int>(type), GuitarPedalboard::emptySlot, 0}, coast.knobLook, true);
            if (expanded) pedal->details.setToggleState(true, juce::dontSendNotification);
            pedal->setSize(faceWidth, faceHeight);
            return pedal;
        };
        const auto measure = [&](const GuitarPedalboardEditor::PedalView& pedal) -> std::optional<KnobRows> {
            const auto columns = pedal.usesThreeColumnControls() ? 3 : 2;
            const auto width = columnWidth / columns;
            KnobRows rows;
            for (const auto& control : pedal.controls)
            {
                const auto& knob = control->knob;
                if (!knob.isVisible() || !knob.isRotary()) continue;
                const auto bounds = knob.getBounds();
                const auto y = bounds.getY() + bounds.getHeight() * 0.5;
                const auto x = bounds.getX() + bounds.getWidth() * 0.5;
                const auto found = std::find(centres.begin(), centres.end(), y);
                const auto column = x - (11 + width * 0.5);
                if (found == centres.end() || column < 0 || column >= columns * width ||
                    column != width * std::floor(column / width) || !pedal.faceBounds.contains(bounds) ||
                    !pedal.faceBounds.contains(control->label.getBounds()))
                {
                    std::fprintf(stderr, "Off-grid Sound Meadow knob on %s (%s) at %.1f, %.1f.\n",
                        GuitarPedalboard::names[pedal.id], knob.getTitle().toRawUTF8(), x, y);
                    return std::nullopt;
                }
                rows[static_cast<size_t>(found - centres.begin())].add(juce::String(x));
            }
            return rows;
        };

        constexpr std::array samples {PedalType::phaser, PedalType::booster, PedalType::compactReverb,
            PedalType::tuner, PedalType::expressionPitch, PedalType::crimsonOverdrive, PedalType::goldCascade};
        constexpr std::array newPedals {PedalType::hushGate, PedalType::contourComp, PedalType::graniteDrive,
            PedalType::tideChorus, PedalType::prismFlange, PedalType::cascadePhase, PedalType::signalDelay, PedalType::glimmerReverb, PedalType::envelopeTremolo};
        const auto makePreview = [&](auto count) {
            return folder == juce::File{} ? juce::Image{} :
                juce::Image(juce::Image::RGB, static_cast<int>(count) * (faceWidth + 12) + 12, faceHeight + 24, true);
        };
        auto preview = makePreview(samples.size());
        auto newPreview = makePreview(newPedals.size());
        if (newPreview.isValid())
        {
            {
                juce::Graphics graphics(newPreview);
                graphics.fillAll(juce::Colour(0xff13263a));
                for (size_t i = 0; i < newPedals.size(); ++i)
                {
                    const auto pedal = fixture(newPedals[i]);
                    const auto raised = pedal->createComponentSnapshot(pedal->getLocalBounds());
                    graphics.drawImageAt(raised, 12 + static_cast<int>(i) * (faceWidth + 12), 12);
                }
            }
            auto output = folder.getChildFile("Sound Meadow New Pedals.png").createOutputStream();
            if (!output || !output->setPosition(0) || output->truncate().failed() ||
                !juce::PNGImageFormat().writeImageToStream(newPreview, *output)) return false;
        }

        for (size_t id = 0; id < GuitarPedalboard::pedalCount; ++id)
        {
            const auto type = static_cast<PedalType>(id);
            const auto hasDetails = type == PedalType::phaser || type == PedalType::booster;
            const auto pedal = fixture(type, hasDetails);
            auto rows = measure(*pedal);
            if (!rows) return false;
            if (hasDetails)
            {
                const auto collapsed = measure(*fixture(type));
                if (!collapsed || (*collapsed)[0].size() != 1 || (*collapsed)[0][0] != (*rows)[0][0] ||
                    std::any_of(collapsed->begin() + 1, collapsed->end(), [](const auto& row) { return !row.isEmpty(); }))
                    return false;
            }

            juce::String notes;
            if (hasDetails) notes = "Details open shows the full grid. Closed shows the first knob in the same cell.";
            else if (type == PedalType::tuner) notes = "A4 knob on row 1. Tuning controls and screen use a dedicated layout.";
            else if (type == PedalType::expressionPitch) notes = "Mix knob on row 1. The treadle spans the left side.";
            else if (type == PedalType::graphicEq) notes = "Eight vertical faders.";
            else if (pedal->usesThreeColumnControls()) notes = "Three compact columns leave room for mode switches.";
            else if (std::all_of(rows->begin(), rows->end(), [](const auto& row) { return row.isEmpty(); })) notes = "Mode switches only.";

            report << "| " << GuitarPedalboard::names[id];
            for (size_t row = 0; row < rows->size(); ++row)
            {
                (*rows)[row].sortNatural();
                report << " | ";
                if ((*rows)[row].isEmpty()) report << "-";
                else report << centres[row] << " (" << (*rows)[row].joinIntoString(", ") << ")";
            }
            report << " | " << notes << " |\n";

            const auto sample = std::find(samples.begin(), samples.end(), type);
            if (preview.isValid() && sample != samples.end())
            {
                juce::Graphics g(preview);
                g.drawImageAt(pedal->createComponentSnapshot(pedal->getLocalBounds()),
                    12 + static_cast<int>(sample - samples.begin()) * (faceWidth + 12), 12);
            }
        }
        if (folder == juce::File{}) return true;
        auto output = folder.getChildFile("Sound Meadow knob grid.png").createOutputStream();
        return folder.getChildFile("Sound Meadow pedal knob audit.md").replaceWithText(report) &&
            output && output->setPosition(0) && output->truncate().wasOk() &&
            juce::PNGImageFormat().writeImageToStream(preview, *output);
    }

    static bool checkIvoryLayout(GuitarPedalboardEditor& original, GuitarPedalboardEditor& ivory)
    {
        if (original.ivory || !ivory.ivory || original.getWidth() != ivory.getWidth()) return false;
        const auto screen = ivory.ivoryScreenBounds();
        const auto performance = ivory.performance.getBounds();
        const auto library = ivory.library.getBounds();
        for (auto* action : {&ivory.openPatchButton, &ivory.savePatchButton, &ivory.cancelButton, &ivory.okButton})
            if (!action->icon || action->getButtonText().isNotEmpty() || action->getTooltip().isEmpty() ||
                !action->getWantsKeyboardFocus() || action->getLocalBounds() != juce::Rectangle<int>(36, 36)) return false;
        if (ivory.openPatchButton.getTitle() != tr("Open...") || ivory.savePatchButton.getTitle() != tr("Save...") ||
            ivory.savePatchButton.getX() - ivory.openPatchButton.getRight() != SettingsPanel::padding ||
            ivory.okButton.getX() - ivory.cancelButton.getRight() != SettingsPanel::padding) return false;
        constexpr auto padding = SettingsPanel::padding;
        if (library.getY() - screen.getBottom() != padding ||
            performance.getY() - library.getBottom() != padding ||
            ivory.getHeight() - instrumentPanel::footerHeight - performance.getBottom() != padding) return false;
        for (size_t i = 0; i < 2; ++i)
        {
            const auto* before = original.pedals[i].get();
            const auto* after = ivory.pedals[i].get();
            if (!before || !after || before->getLocalBounds() != after->getLocalBounds() ||
                after->foot.getWidth() != 25 || after->foot.getHeight() != 27 ||
                after->foot.getBounds().getCentre() != after->treadBounds.getCentre() ||
                after->treadBounds.getHeight() != 27 || after->treadBounds.getHeight() >= before->treadBounds.getHeight() ||
                GuitarPedalboardEditor::slotEnclosure(ivory.slotArea(i) - ivory.ivoryDeck.getPosition()) !=
                    GuitarPedalboardEditor::pedalEnclosure(after->getLocalBounds()).transformedBy(after->getTransform()) ||
                before->faceBounds.getPosition() != after->faceBounds.getPosition() ||
                before->titleBounds.getHeight() != after->titleBounds.getHeight() ||
                !screen.contains(ivory.getLocalArea(after, after->getLocalBounds()))) return false;
        }
        GuitarPedalboardEditor::PedalView dual(ivory,
            {static_cast<int>(PedalType::amberSustain), GuitarPedalboard::emptySlot, 0}, ivory.knobLook, true);
        dual.setSize(GuitarPedalboardEditor::thumbnailWidth, GuitarPedalboardEditor::pedalBodyHeight);
        const auto first = dual.foot.getBounds(), second = dual.secondaryFoot.getBounds();
        if (!dual.secondaryFoot.isVisible() || first.getWidth() != 25 || first.getHeight() != 27 ||
            first.getWidth() != second.getWidth() || first.getHeight() != second.getHeight() ||
            first.getY() != second.getY() || second.getX() - first.getRight() != padding ||
            std::abs(first.getUnion(second).getCentreX() - dual.treadBounds.getCentreX()) > 1 ||
            first.getCentreY() != dual.treadBounds.getCentreY() || !dual.treadBounds.contains(first.getUnion(second))) return false;
        return true;
    }

    static bool checkIvoryControls(GuitarPedalboardEditor& coast, const juce::File& folder)
    {
        const auto save = [&](const char* name) {
            if (folder == juce::File{}) return true;
            auto output = folder.getChildFile(name).createOutputStream();
            return output && output->setPosition(0) && output->truncate().wasOk() &&
                juce::PNGImageFormat().writeImageToStream(coast.createComponentSnapshot(coast.getLocalBounds()), *output);
        };
        juce::ResizableWindow window("Sound Meadow layout test", false);
        window.setContentNonOwned(&coast, true);
        const auto initialWindowWidth = window.getWidth();
        const auto initialEditorWidth = coast.getWidth();
        const auto screenHeight = coast.ivoryScreenBounds().getHeight();
        auto* count = dynamic_cast<juce::Slider*>(coast.performance.findChildWithID("ivory-visible-pedals"));
        if (!count || coast.ivoryScroll.isVisible() || !save("Sound Meadow.png")) return false;
        const auto before = coast.pedalboard.capturePatch();
        const auto originalSlot = coast.slotArea(0);
        const auto* scene = dynamic_cast<const instrumentPanel::SwitchButton*>(coast.performance.findChildWithID("pedal-scene-1"));
        if (!scene || !scene->icon) return false;
        auto* tempo = coast.performance.findChildWithID("pedal-tempo");
        auto* tap = dynamic_cast<instrumentPanel::SwitchButton*>(coast.performance.findChildWithID("pedal-tap"));
        auto* source = coast.performance.findChildWithID("ivory-tempo-source");
        if (!tempo || !tap || !tap->icon || !source) return false;
        auto* bpm = dynamic_cast<juce::Label*>(tempo->findChildWithID("ivory-tempo-value"));
        auto* up = dynamic_cast<juce::Button*>(tempo->findChildWithID("ivory-tempo-up"));
        auto* down = dynamic_cast<juce::Button*>(tempo->findChildWithID("ivory-tempo-down"));
        if (!bpm || !up || !down || !up->onClick || !down->onClick ||
            up->getX() != down->getX() || up->getBottom() > down->getY() ||
            tap->getBounds().getWidth() != reverbLab::selectorSize ||
            tap->getBounds().getHeight() != reverbLab::selectorSize ||
            tempo->getX() - source->getRight() != SettingsPanel::padding ||
            tap->getX() - tempo->getRight() != SettingsPanel::padding) return false;
        auto* expression = dynamic_cast<juce::Slider*>(coast.performance.findChildWithID("pedal-expression"));
        auto* quality = dynamic_cast<juce::Button*>(coast.performance.findChildWithID("ivory-drive-quality"));
        auto* echo = dynamic_cast<juce::Button*>(coast.performance.findChildWithID("ivory-echo-trails"));
        if (!expression || !expression->isRotary() || !quality || !echo ||
            !expression->getTooltip().startsWith(tr("Expression")) || !quality->getTooltip().startsWith(tr("Drive quality")) ||
            !echo->getTooltip().startsWith(tr("Echo trails"))) return false;
        const auto savedExpression = expression->getValue();
        expression->setValue(65.0, juce::sendNotificationSync);
        if (std::abs(coast.pedalboard.expressionControl->get() - 65.0f) > 0.01f) return false;
        expression->setValue(savedExpression, juce::sendNotificationSync);
        const auto captionBelow = [&](const juce::String& text, const juce::Component& control, const char* hint = nullptr) {
            for (auto* child : coast.performance.getChildren())
                if (auto* caption = dynamic_cast<juce::Label*>(child); caption && caption->getText() == tr(text))
                    return caption->getY() >= control.getBottom() &&
                           caption->getBounds().getX() <= control.getBounds().getCentreX() &&
                           caption->getRight() > control.getBounds().getCentreX() &&
                           (!hint || caption->getTooltip() == tr(hint));
            return false;
        };
        const std::array performanceControls {static_cast<const juce::Component*>(scene),
            static_cast<const juce::Component*>(source), static_cast<const juce::Component*>(tap),
            static_cast<const juce::Component*>(expression), static_cast<const juce::Component*>(quality),
            static_cast<const juce::Component*>(echo), static_cast<const juce::Component*>(count)};
        std::array<juce::Rectangle<int>, performanceControls.size()> sixPedalBounds {};
        for (int position = 0; position < 4; ++position)
        {
            count->setValue(position, juce::sendNotificationSync);
            const auto visible = 6 + 2 * position;
            const auto view = coast.slotViewportBounds();
            const auto widthReduction = (12 - visible) * coast.ivorySlotPitch;
            if (coast.getWidth() != initialEditorWidth - widthReduction || window.getWidth() != initialWindowWidth - widthReduction ||
                coast.ivoryVisiblePedals != visible || view.getWidth() != visible * coast.ivorySlotPitch ||
                coast.slotArea(0).getWidth() != originalSlot.getWidth() || coast.slotArea(0).getHeight() != originalSlot.getHeight() ||
                !view.contains(coast.slotArea(static_cast<size_t>(visible - 1))) ||
                coast.ivoryScroll.isVisible() != (position != 3) || coast.ivoryScreenBounds().getHeight() != screenHeight ||
                coast.performance.getY() - coast.library.getBottom() != SettingsPanel::padding ||
                !captionBelow(trf("Scene {0}", {juce::String(coast.pedalboard.scene() + 1)}), *scene) || !captionBelow("Expr", *expression, "Expression") ||
                !captionBelow("Quality", *quality, "Drive quality") || !captionBelow("Echo", *echo, "Echo trails") ||
                !captionBelow("Visible pedals", *count)) return false;
            auto right = scene->getRight();
            constexpr auto size = reverbLab::selectorSize;
            for (const auto* control : std::initializer_list<const juce::Component*>{scene, source, tap, expression, quality, echo})
                if (control->getWidth() != size || control->getHeight() != size) return false;
            for (int i = 2; i <= GuitarPedalboard::sceneCount; ++i)
            {
                const auto* next = coast.performance.findChildWithID("pedal-scene-" + juce::String(i));
                if (!next || next->getX() != right + SettingsPanel::padding || next->getY() != scene->getY() || next->getWidth() != size) return false;
                right = next->getRight();
            }
            constexpr auto gap = SettingsPanel::padding;
            const auto wrapped = expression->getY() != scene->getY();
            if (source->getX() - right != instrumentPanel::SpaceControls::groupGap ||
                quality->getX() - expression->getRight() != gap || echo->getX() - quality->getRight() != gap ||
                count->getX() - echo->getRight() < gap || count->getBounds().getCentreY() != expression->getBounds().getCentreY())
                return false;
            if (wrapped)
            {
                if (expression->getY() - scene->getBottom() < gap ||
                    std::abs(expression->getX() + count->getRight() - coast.performance.getWidth()) > 1 ||
                    std::abs(scene->getX() + tap->getRight() - coast.performance.getWidth()) > 1) return false;
            }
            else if (expression->getX() - tap->getRight() != gap ||
                     std::abs(scene->getX() + count->getRight() - coast.performance.getWidth()) > 1) return false;
            for (size_t i = 0; i < performanceControls.size(); ++i)
            {
                const auto bounds = coast.getLocalArea(performanceControls[i], performanceControls[i]->getLocalBounds());
                if (position == 0) sixPedalBounds[i] = bounds;
                else if (bounds != sixPedalBounds[i]) return false;
            }
        }
        count->setValue(0, juce::sendNotificationSync);
        const auto leftmost = GuitarPedalboard::slotCount - 1;
        if (coast.slotAt(coast.slotArea(leftmost).getCentre()) || !save("Sound Meadow 6 pedals.png")) return false;
        coast.ivoryScroll.setCurrentRangeStart(0, juce::sendNotificationSync);
        if (coast.slotAt(coast.slotArea(leftmost).getCentre()) != leftmost ||
            coast.pedalboard.layout()[leftmost].type != static_cast<int>(PedalType::graphicEq) ||
            coast.pedalboard.capturePatch() != before) return false;
        count->setValue(3, juce::sendNotificationSync);

        for (const auto* id : {"ivory-tempo-source", "ivory-drive-quality", "ivory-echo-trails"})
        {
            auto* button = dynamic_cast<instrumentPanel::SwitchButton*>(coast.performance.findChildWithID(id));
            if (!button || !button->isVisible()) return false;
            const auto start = button->getToggleState();
            button->onClick();
            if (button->getToggleState() == start) return false;
            button->onClick();
        }
        if (!coast.ivoryPatchesButton || !coast.ivoryPatchesButton->isVisible()) return false;
        coast.ivoryPatchesButton->onClick();
        if (!coast.ivoryBrowser || !coast.ivoryBrowser->isVisible() || !coast.ivoryPatchesButton->getToggleState() ||
            coast.getWidth() != initialEditorWidth + PluginPresetPanel::width ||
            coast.ivoryBrowser->getX() - coast.ivoryScreenBounds().getRight() != SettingsPanel::padding ||
            coast.getWidth() - coast.ivoryBrowser->getRight() != SettingsPanel::padding ||
            coast.slotArea(0) != originalSlot || !save("Sound Meadow patches.png")) return false;
        const auto outerMargin = coast.getHeight() - instrumentPanel::footerHeight - coast.ivoryBrowser->getBottom();
        if (outerMargin != SettingsPanel::padding) return false;
        auto* frame = coast.ivoryBrowser->getChildComponent(0);
        const auto* presetSearch = frame->findChildWithID("pedal-patch-search");
        const auto* presetSource = frame->findChildWithID("pedal-patch-source");
        const auto* presetStyle = frame->findChildWithID("pedal-patch-style");
        const auto* presetList = frame->findChildWithID("pedal-patch-results");
        constexpr auto padding = SettingsPanel::padding;
        if (!presetSearch || !presetSource || !presetStyle || !presetList ||
            presetSearch->getX() != padding || frame->getWidth() - presetSearch->getRight() != padding ||
            presetSource->getY() - presetSearch->getBottom() != padding || presetStyle->getY() != presetSource->getY() ||
            presetStyle->getX() - presetSource->getRight() != padding || presetStyle->getWidth() != presetSource->getWidth() ||
            presetList->getY() - presetSource->getBottom() != padding) return false;
        const auto drawerWidth = coast.getWidth();
        count->setValue(0, juce::sendNotificationSync);
        if (coast.getWidth() != drawerWidth - 6 * coast.ivorySlotPitch || !coast.ivoryBrowser->isVisible()) return false;
        count->setValue(3, juce::sendNotificationSync);
        coast.ivoryPatchesButton->onClick();
        if (coast.ivoryBrowser->isVisible() || coast.getWidth() != initialEditorWidth) return false;
        bpm->setText("137.5", juce::sendNotificationSync);
        if (std::abs(coast.pedalboard.tempo->get() - 137.5f) > 0.01f ||
            coast.pedalboard.tempoSource->getIndex() != 1) return false;
        up->onClick();
        if (bpm->getText() != "138.5") return false;
        down->onClick();
        if (bpm->getText() != "137.5") return false;
        bpm->setText("..1", juce::sendNotificationSync);
        if (bpm->getText() != "137.5") return false;
        coast.ivoryPatchesButton->onClick();
        const PedalboardPatchBrowser::Patch factory{};
        if (coast.ivoryBrowser->onPreview(factory).isNotEmpty() || coast.pedalboard.capturePatch() == before) return false;
        coast.cancelButton.onClick();
        return coast.openingPatch.isEmpty() && coast.pedalboard.capturePatch() == before;
    }

    static bool checkIvoryAccept(GuitarPedalboardEditor& coast)
    {
        if (!coast.pedalboard.setPedal(2, static_cast<int>(PedalType::blues))) return false;
        const auto edited = coast.pedalboard.capturePatch();
        coast.okButton.onClick();
        return coast.openingPatch.isEmpty() && coast.pedalboard.capturePatch() == edited;
    }

    static bool check(GuitarPedalboardEditor& editor, const juce::File& folder)
    {
        const auto save = [&](const char* name) {
            if (folder == juce::File{}) return true;
            auto output = folder.getChildFile(name).createOutputStream();
            return output && output->setPosition(0) && output->truncate().wasOk() &&
                juce::PNGImageFormat().writeImageToStream(editor.createComponentSnapshot(editor.getLocalBounds()), *output);
        };
        auto* first = editor.palette[static_cast<size_t>(PedalType::blues)].get();
        auto* second = editor.palette[static_cast<size_t>(PedalType::super)].get();
        auto* onBoard = editor.pedals[0].get();
        if (!first->isVisible() || !second->isVisible() || !onBoard || onBoard->controls.empty() ||
            first->getWidth() != 77 || first->getHeight() != 134 || !save("Pedals at rest.png")) return false;
        const auto firstBounds = first->getBounds();
        const auto secondBounds = second->getBounds();
        const auto boardBounds = editor.getLocalArea(onBoard, onBoard->getLocalBounds());
        const auto checkZoom = [&](auto* tile, const char* file) {
            editor.refreshPedalZoom(tile);
            const auto preview = editor.zoomPreview.getBounds();
            const auto thumbnail = editor.getLocalArea(tile, tile->getLocalBounds());
            return editor.zoomPreview.isVisible() && editor.zoomPreview.image == tile->image &&
                editor.getLocalBounds().contains(preview) && preview.contains(thumbnail) &&
                preview.getHeight() * 4 == editor.slotTargets[0].getHeight() * 3 &&
                editor.getComponentAt(thumbnail.getCentre()) == tile && save(file);
        };
        if (!checkZoom(first, "Library first pedal hovered.png") ||
            !checkZoom(second, "Library second pedal hovered.png")) return false;
        editor.refreshPedalZoom(&onBoard->controls.front()->knob);
        return !editor.zoomPreview.isVisible() && editor.zoomPreview.image.isNull() &&
            first->getBounds() == firstBounds && second->getBounds() == secondBounds &&
            editor.getLocalArea(onBoard, onBoard->getLocalBounds()) == boardBounds && save("Board size fixed.png");
    }
};
}

namespace
{
using Board = studio::GuitarPedalboard;
using Pedal = studio::PedalType;
constexpr int block = 512, rate = 48000;
constexpr auto cycle = juce::MathConstants<double>::twoPi;

struct Clock final : juce::AudioPlayHead
{
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setBpm(bpm);
        info.setPpqPosition(frames * bpm / (60.0 * rate));
        info.setIsPlaying(true);
        return info;
    }
    double bpm = 120;
    int64_t frames = 0;
};

struct Fixture
{
    Fixture()
    {
        clear();
        board->prepareToPlay(rate, block);
        board->setPlayHead(&clock);
    }
    ~Fixture() { board->setPlayHead(nullptr); }

    void clear() const { for (size_t i = 0; i < Board::slotCount; ++i) board->setPedal(i, Board::emptySlot); }
    const Board::Pedal& place(size_t slot, Pedal type) const
    {
        board->setPedal(slot, static_cast<int>(type));
        return board->controls(board->layout()[slot]);
    }
    static void set(juce::RangedAudioParameter* parameter, float value) { parameter->setValueNotifyingHost(parameter->convertTo0to1(value)); }

    template <typename Source>
    std::vector<float> render(int frames, Source&& source)
    {
        std::vector<float> result;
        for (int start = 0; start < frames; start += block)
        {
            for (int i = 0; i < block; ++i)
            {
                const auto sample = static_cast<float>(source(start + i));
                audio.setSample(0, i, sample);
                audio.setSample(1, i, sample);
            }
            board->processBlock(audio, midi);
            midi.clear();
            clock.frames += block;
            result.insert(result.end(), audio.getReadPointer(0), audio.getReadPointer(0) + block);
        }
        return result;
    }

    void send(int controller, int value) { midi.addEvent(juce::MidiMessage::controllerEvent(1, controller, value), 0); }

    std::unique_ptr<Board> board = std::make_unique<Board>();
    Clock clock;
    juce::AudioBuffer<float> audio {2, block};
    juce::MidiBuffer midi;
};

double level(const std::vector<float>& audio, double frequency, int begin)
{
    std::complex<double> sum;
    for (auto i = static_cast<size_t>(begin); i < audio.size(); ++i)
        sum += static_cast<double>(audio[i]) * std::polar(1.0, -cycle * frequency * static_cast<double>(i) / rate);
    return 2 * std::abs(sum) / static_cast<double>(audio.size() - static_cast<size_t>(begin));
}

float peak(const std::vector<float>& audio, size_t begin = 0, size_t end = std::numeric_limits<size_t>::max())
{
    auto result = 0.0f;
    for (auto i = begin; i < std::min(end, audio.size()); ++i) result = std::max(result, std::abs(audio[i]));
    return result;
}

const auto impulse = [](int i) { return i == 0 ? 0.8 : 0.0; };
// Give the delay detectors a short silent lead-in before the click.
const auto click = [](int i) { return i == 16 ? 0.8 : 0.0; };
const auto silence = [](int) { return 0.0; };

int testStrumTuner()
{
    for (int flat : {0, 2})
    {
        studio::PitchTuner::Snapshot snap {std::vector<float>(6720), 48000};
        const std::array errors {-20, 15, 0, 20, -15, 10};
        for (size_t s = 0; s < errors.size(); ++s)
        {
            const auto hz = 442 * std::exp2((studio::PitchTuner::openGuitarNotes[s] - flat - 69 + errors[s] / 100.0) / 12.0);
            for (size_t i = 0; i < snap.samples.size(); ++i)
                snap.samples[i] += static_cast<float>(0.1 * std::sin(cycle * hz * i / snap.rate));
        }
        const auto result = studio::PitchTuner::guitarStrings(snap, 442, flat);
        for (size_t i = 0; i < errors.size(); ++i)
            if (!result[i] || std::abs(*result[i] - errors[i]) > 6) return 1891;
        for (size_t i = 0; i < snap.samples.size(); ++i)
        {
            const auto phase = cycle * 82.4069 * i / snap.rate;
            snap.samples[i] = static_cast<float>(0.3 * std::sin(phase) + 0.08 * std::sin(3 * phase) + 0.06 * std::sin(4 * phase));
        }
        const auto single = studio::PitchTuner::guitarStrings(snap, 440, 0);
        if (!single[0] || std::count_if(single.begin(), single.end(), [](auto c) { return c.has_value(); }) != 1) return 1892;
    }
    return 0;
}

int testTempo()
{
    Fixture test;
    const auto& delay = test.place(0, Pedal::delay);
    test.set(delay.sync, 8); // Dotted eighth
    test.clock.bpm = 100;
    const auto echo = test.render(rate, click);
    const auto found = std::max_element(echo.begin() + 100, echo.end()) - echo.begin();
    if (std::abs(static_cast<int>(found) - 21616) > 2)
        return 1801;
    if (studio::PedalboardTiming{2, false}.value(6, 60, {55, 460}) != 250.0f) return 1802;

    // Two footswitch taps half a second apart select 120 BPM.
    test.send(Board::tapController, 127);
    test.render(24064, silence);
    test.send(Board::tapController, 127);
    test.render(block, silence);
    if (test.board->tempoSource->getIndex() != 1 || std::abs(test.board->tempo->get() - 120.0f) > 0.5f) return 1803;

    test.set(test.board->tempoSource, 0);
    const auto& tremolo = test.place(0, Pedal::tremolo);
    test.set(tremolo.sync, 6);
    test.set(tremolo.knobs[1], 100);
    test.clock.bpm = 120;
    test.clock.frames = 0;
    const auto pulses = test.render(rate, [](int) { return 0.5; });
    return pulses[10] > 0.49f && pulses[12000] < 0.01f && pulses[24000] > 0.49f ? 0 : 1804;
}

int testScenes()
{
    Fixture test;
    const auto& boost = test.place(0, Pedal::booster);
    test.set(boost.knobs[0], 0);
    test.board->selectScene(1);
    if (test.board->scene() != 1 || std::abs(test.board->value(test.board->layout()[0], 0)) > 0.01f) return 1810;
    test.set(boost.knobs[0], 12);
    const auto constant = [](int) { return 0.1; };
    test.render(2 * block, constant);
    test.send(Board::sceneController, 0);
    const auto changed = test.render(4 * block, constant);
    const auto loud = 0.1f * juce::Decibels::decibelsToGain(12.0f);
    if (std::abs(changed.front() - loud) > 0.002f || std::abs(changed.back() - 0.1f) > 0.001f) return 1811;
    test.midi.addEvent(juce::MidiMessage::programChange(1, 1), 0);
    if (std::abs(test.render(4 * block, constant).back() - loud) > 0.001f) return 1812;
    test.midi.addEvent(juce::MidiMessage::programChange(1, 0), 384);
    const auto scheduled = test.render(block, constant);
    if (std::abs(scheduled[383] - loud) > 0.001f || std::abs(scheduled[384] - loud) > 0.001f ||
        scheduled.back() >= loud - 0.05f || test.board->scene() != 0) return 1812;
    test.board->selectScene(1);

    const auto& added = test.place(1, Pedal::overdrive);
    test.set(added.knobs[1], 30);
    test.board->selectScene(0);
    if (!added.on->get() || test.board->value(test.board->layout()[1], 1) > 13) return 1813;
    test.board->setExpression(test.board->layout()[0], 0, std::pair{0.25f, 0.75f});
    juce::MemoryBlock saved, again;
    test.board->getStateInformation(saved);
    const auto reopened = std::make_unique<Board>();
    reopened->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    reopened->getStateInformation(again);
    if (again != saved || reopened->expressions() != test.board->expressions()) return 1814;
    // Boards saved before scenes keep their original sound.
    juce::MemoryBlock legacy;
    {
        constexpr int versionFourteenParameters = 481;
        juce::MemoryOutputStream stream(legacy, false);
        stream.writeInt(14);
        for (int i = 0; i < versionFourteenParameters; ++i) stream.writeFloat(test.board->getParameters()[i]->getValue());
        for (const auto& slot : test.board->layout())
        {
            stream.writeInt(slot.type);
            stream.writeInt(slot.bank);
        }
    }
    const auto upgraded = std::make_unique<Board>();
    upgraded->setStateInformation(legacy.getData(), static_cast<int>(legacy.getSize()));
    if (upgraded->fineDrives() || upgraded->hasTrails() || upgraded->scene() != 0 ||
        upgraded->layout()[1].type != static_cast<int>(Pedal::overdrive) ||
        upgraded->value(upgraded->layout()[0], 0) != test.board->value(test.board->layout()[0], 0)) return 1819;
    reopened->selectScene(1);
    if (std::abs(reopened->value(reopened->layout()[0], 0) - 12) > 0.01f) return 1815;
    // A truncated scene must leave the board alone.
    reopened->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()) - 4);
    if (reopened->scene() != 1) return 1816;
    const juce::TemporaryFile patch(Board::patchExtension);
    if (test.board->savePatch(patch.getFile()).isNotEmpty() || reopened->openPatch(patch.getFile()).isNotEmpty() || reopened->scene() != 0) return 1817;
    for (int i = 1; i < Board::sceneCount; ++i) test.board->selectScene(i);
    return test.board->savePatch(patch.getFile()).isEmpty() && reopened->openPatch(patch.getFile()).isEmpty() &&
        reopened->scene() == Board::sceneCount - 1 ? 0 : 1818;
}

int testTrailsAndExpression()
{
    Fixture test;
    const auto& delay = test.place(0, Pedal::delay);
    for (const auto keep : {true, false})
    {
        test.board->setTrails(keep);
        delay.on->setValueNotifyingHost(1);
        test.render(block, click);
        delay.on->setValueNotifyingHost(0);
        if ((peak(test.render(rate / 2, silence)) > 0.05f) != keep) return 1820;
        if (keep && peak(test.render(8 * rate, silence), static_cast<size_t>(7.5 * rate)) != 0) return 1821;
    }
    const auto& boost = test.place(0, Pedal::booster);
    const auto slot = test.board->layout()[0];
    const auto heel = boost.knobs[0]->convertTo0to1(-12), toe = boost.knobs[0]->convertTo0to1(12);
    if (!test.board->setExpression(slot, 0, std::pair{heel, toe})) return 1822;
    const auto constant = [](int) { return 0.1; };
    const auto low = test.render(rate / 4, constant).back();
    test.send(Board::expressionController, 127);
    const auto sweep = test.render(rate / 4, constant);
    if (std::abs(low - 0.0251f) > 0.0005f || std::abs(sweep.back() - 0.398f) > 0.003f) return 1823;
    for (size_t i = 1; i < sweep.size(); ++i)
        if (std::abs(sweep[i] - sweep[i - 1]) > 0.06f) return 1824;
    test.clear();
    return test.board->expressions()[0].bank == Board::emptySlot ? 0 : 1825;
}

int testDrives()
{
    // 5 kHz harmonics fold back to 2 kHz at 48 kHz without oversampling.
    const auto tone = [](int i) { return 0.5 * std::sin(cycle * 5000 * i / rate); };
    Fixture test;
    const auto& drive = test.place(0, Pedal::distortion);
    test.set(drive.knobs[2], 90);
    const auto latency = test.board->getLatencySamples();
    const auto fine = test.render(rate / 2, tone);
    drive.on->setValueNotifyingHost(0);
    const auto bypassed = test.render(4 * block, impulse);
    if (latency <= 0 || latency > 16 || test.board->getLatencySamples() != latency || bypassed[static_cast<size_t>(latency)] != 0.8f) return 1830;
    drive.on->setValueNotifyingHost(1);
    test.board->setFineDrives(false);
    if (test.board->getLatencySamples() != 0) return 1831;
    const auto original = test.render(rate / 2, tone);
    double fineAlias = 0, originalAlias = 0;
    for (const auto frequency : {2000.0, 3000.0, 7000.0, 8000.0, 12000.0, 13000.0})
    {
        fineAlias += level(fine, frequency, 9600);
        originalAlias += level(original, frequency, 9600);
    }
    const auto ratio = level(fine, 5000, 9600) / level(original, 5000, 9600);
    std::fprintf(stderr, "Pedalboard distortion aliasing %.5f original, %.5f high quality, level ratio %.3f, latency %d.\n",
                 originalAlias, fineAlias, ratio, latency);
    if (fineAlias > originalAlias * 0.25 || ratio < 0.7 || ratio > 1.4) return 1832;

    test.board->setFineDrives(true);
    const auto guitar = [](int i) { return 0.2 * std::sin(cycle * 220 * i / rate); };
    for (size_t type = 0; type < Board::pedalCount; ++type)
    {
        if (!studio::PedalboardVoice::isDrive(static_cast<Pedal>(type))) continue;
        test.place(0, static_cast<Pedal>(type));
        const auto high = level(test.render(rate / 4, guitar), 220, 4800);
        test.board->setFineDrives(false);
        const auto plain = level(test.render(rate / 4, guitar), 220, 4800);
        test.board->setFineDrives(true);
        if (!(high > plain * 0.8 && high < plain * 1.25))
        {
            std::fprintf(stderr, "%s level changed from %.4f to %.4f with high quality drives.\n", Board::names[type], plain, high);
            return 1833;
        }
    }
    return 0;
}

int testDriveBypassHistory()
{
    Fixture test;
    const auto& drive = test.place(0, Pedal::hardClip);
    const auto latency = test.board->getLatencySamples();
    test.render(8 * block, [](int i) { return 0.32 * std::sin(cycle * 375 * i / rate); });
    drive.on->setValueNotifyingHost(0);
    test.render(8 * block, silence);
    drive.on->setValueNotifyingHost(1);
    const auto residual = peak(test.render(block, silence));
    if (latency <= 0 || test.board->getLatencySamples() != latency || residual > 1.0e-6f)
    {
        std::fprintf(stderr, "Drive re-enable left %.8f of stale output at latency %d.\n", residual, latency);
        return 2200;
    }
    return 0;
}

int testOrangeEdgeStack()
{
    constexpr int settled = 8192;
    Fixture test;
    const auto& drive = test.place(0, Pedal::hardClip);
    const auto tone = [](double hz, float amplitude) {
        return [=](int i) { return amplitude * std::sin(cycle * hz * i / rate); };
    };
    const auto response = [&](double hz, float position) {
        test.set(drive.knobs[2], position);
        const auto audio = test.render(16384, tone(hz, 0.007f));
        return level(audio, hz, settled);
    };

    for (bool highQuality : {false, true})
    {
        test.board->setFineDrives(highQuality);
        test.set(drive.knobs[1], 23);
        const auto bassAtDark = response(187.5, 10);
        const auto bassAtBright = response(187.5, 90);
        const auto trebleAtDark = response(2250, 10);
        const auto trebleAtBright = response(2250, 90);
        const auto scoop = response(562.5, 50);
        const auto bass = response(187.5, 50);
        const auto treble = response(2250, 50);
        const auto renderDrive = [&](float gain) {
            test.set(drive.knobs[1], gain);
            return test.render(16384, tone(187.5, .12f));
        };
        const auto lowDrive = renderDrive(6);
        const auto highDrive = renderDrive(36);
        const auto harmonic = [](const auto& audio) { return level(audio, 562.5, settled) / level(audio, 187.5, settled); };
        std::fprintf(stderr, "Orange Edge (%s): tone bass %.5f/%.5f, treble %.5f/%.5f, mid %.5f vs %.5f/%.5f; third harmonic %.4f/%.4f.\n",
                     highQuality ? "oversampled" : "standard", bassAtDark, bassAtBright, trebleAtDark, trebleAtBright,
                     scoop, bass, treble, harmonic(lowDrive), harmonic(highDrive));
        if (bassAtDark < 1.7 * bassAtBright || trebleAtBright < 2.5 * trebleAtDark ||
            scoop >= 0.95 * std::min(bass, treble) || harmonic(lowDrive) > 0.04 ||
            harmonic(highDrive) < 0.11 || level(highDrive, 187.5, settled) < .07 ||
            peak(highDrive, settled) > 0.65f) return 2201;
    }
    size_t rock = 0, presetIndex = 0;
    const auto& styles = studio::pedalboardFactoryStyles;
    for (; rock < styles.size(); ++rock)
    {
        const auto& bank = styles[rock].patches;
        const auto found = std::find_if(bank.begin(), bank.end(), [](const auto& item) {
            return std::string_view{item.name} == "Edge and Sustain";
        });
        if (found == bank.end()) continue;
        presetIndex = static_cast<size_t>(found - bank.begin());
        break;
    }
    if (rock == styles.size() || !test.board->loadFactoryPatch(rock, presetIndex)) return 2202;
    const auto layout = test.board->layout();
    if (layout[0].type != static_cast<int>(Pedal::compressor) || layout[1].type != static_cast<int>(Pedal::hardClip) ||
        !test.board->controls(layout[0]).on->get() || !test.board->controls(layout[1]).on->get()) return 2202;

    const auto chord = [](double strength) {
        return [=](int frame) {
            const auto time = static_cast<double>(frame) / rate;
            const auto body = .55 * std::sin(cycle * 82.4069 * time) +
                              .26 * std::sin(cycle * 123.4708 * time) + .19 * std::sin(cycle * 164.8138 * time);
            const auto edge = .22 * std::exp(-19 * time) * std::sin(cycle * 659.2552 * time);
            return strength * (std::exp(-2.2 * time) * body + edge);
        };
    };
    test.board->reset();
    const auto quiet = test.render(16384, chord(.065));
    test.board->reset();
    const auto hard = test.render(16384, chord(.29));
    const auto quietPeak = peak(quiet, 2048, 8192), hardPeak = peak(hard, 2048, 8192);
    if (!std::all_of(hard.begin(), hard.end(), [](float value) { return std::isfinite(value); }) ||
        quietPeak < .022f || hardPeak < 1.25f * quietPeak || hardPeak > .55f ||
        level(hard, 123.4708, settled) < .010) return 2203;
    std::fprintf(stderr, "Edge and Sustain chord peaks at two pick strengths: %.4f / %.4f.\n", quietPeak, hardPeak);
    return 0;
}

int testGraphicFaderPopup()
{
    Fixture test;
    const auto& eq = test.place(0, Pedal::graphicEq);
    const std::unique_ptr<juce::AudioProcessorEditor> editor(test.board->createEditor());
    const auto find = [](const auto& recur, juce::Component& owner) -> juce::Slider* {
        if (owner.getComponentID() == "pedal-graphic-eq-0") return dynamic_cast<juce::Slider*>(&owner);
        for (auto* child : owner.getChildren())
            if (auto* found = recur(recur, *child)) return found;
        return nullptr;
    };
    auto* fader = find(find, *editor);
    if (!fader || fader->getSliderStyle() != juce::Slider::LinearVertical) return 2204;
    const auto event = [&](int buttons) {
        const auto input = juce::Desktop::getInstance().getMainMouseSource();
        const juce::Point<float> point {fader->getWidth() * 0.5f, 6.f};
        const auto now = juce::Time::getCurrentTime();
        return juce::MouseEvent(input, point, juce::ModifierKeys(buttons), 0, 0, 0, 0, 0,
                                fader, fader, now, point, now, 1, false);
    };
    const auto before = eq.knobs[0]->getValue();
    const auto sliderBefore = fader->getValue();
    const auto context = event(juce::ModifierKeys::rightButtonModifier);
    fader->mouseDown(context);
    fader->mouseDrag(context);
    fader->mouseUp(context);
    if (eq.knobs[0]->getValue() != before || fader->getValue() != sliderBefore)
    {
        std::fprintf(stderr, "Graphic EQ context gesture moved gain from %.3f to %.3f dB.\n", sliderBefore, fader->getValue());
        return 2204;
    }
    fader->setValue(3.4, juce::sendNotificationSync);
    if (std::abs(eq.knobs[0]->convertFrom0to1(eq.knobs[0]->getValue()) - 3.4f) > .01f) return 2204;
    return 0;
}

int testRouting()
{
    Fixture test;
    const auto& split = test.place(0, Pedal::split);
    const auto& mixer = test.place(4, Pedal::routeMix);
    test.set(split.knobs[1], 1);
    test.set(split.knobs[2], 400);
    const auto tone = [](double hz) { return [hz](int i) { return 0.2 * std::sin(cycle * hz * i / rate); }; };
    for (const auto hz : {60.0, 400.0, 4000.0})
        if (std::abs(level(test.render(rate / 2, tone(hz)), hz, 4800) - 0.2) > 0.004) return 1840;
    test.set(mixer.knobs[3], 1);
    if (level(test.render(rate / 2, tone(60)), 60, 4800) < 0.19 || level(test.render(rate / 2, tone(4000)), 4000, 4800) > 0.001) return 1841;
    test.set(mixer.knobs[3], 0);
    test.set(split.knobs[1], 0);
    test.set(mixer.knobs[7], 1);
    if (peak(test.render(rate / 4, tone(300)), 4800) > 0.0001f) return 1842;
    test.set(mixer.knobs[7], 0);
    test.set(mixer.knobs[4], 100);
    test.set(mixer.knobs[5], 100);
    test.render(rate / 4, tone(300));
    if (test.audio.getMagnitude(0, 0, block) != 0 || test.audio.getMagnitude(1, 0, block) < 0.19f) return 1843;
    // A high-quality drive in one path stays aligned with the clean path.
    test.set(mixer.knobs[4], 0);
    test.set(mixer.knobs[5], 0);
    test.place(2, Pedal::overdrive).on->setValueNotifyingHost(0);
    const auto aligned = test.render(block, impulse);
    return std::abs(aligned[static_cast<size_t>(test.board->getLatencySamples())] - 0.8f) < 0.0001f ? 0 : 1844;
}

int testNewPedals()
{
    Fixture test;
    const auto tone = [](int i) { return 0.2 * std::sin(cycle * 220 * i / rate); };
    const auto& eq = test.place(0, Pedal::parametricEq);
    test.set(eq.knobs[2], 12);
    test.set(eq.knobs[3], 220);
    if (std::abs(level(test.render(rate / 2, tone), 220, 4800) - 0.796) > 0.03) return 1850;
    const auto& ring = test.place(0, Pedal::ringMod);
    test.set(ring.knobs[0], 100);
    test.set(ring.knobs[1], 500);
    const auto ringing = test.render(rate, tone);
    if (level(ringing, 280, 9600) < 0.08 || level(ringing, 720, 9600) < 0.08 || level(ringing, 220, 9600) > 0.005) return 1851;
    const auto& crusher = test.place(0, Pedal::loFi);
    test.set(crusher.knobs[2], 1000);
    if (level(test.render(rate, tone), 780, 9600) < 0.02) return 1852;
    const auto& harmony = test.place(0, Pedal::scaleHarmony);
    test.set(harmony.knobs[0], 100);
    test.set(harmony.knobs[2], 9); // A
    test.set(harmony.knobs[4], 7); // Fifth up
    if (level(test.render(2 * rate, tone), 329.6, rate) < 0.05) return 1853;

    const auto& looper = test.place(0, Pedal::looper);
    if (!test.board->setPedal(3, static_cast<int>(Pedal::looper)) || test.board->layout()[0].type >= 0) return 1854;
    test.render(block, silence);
    test.send(Board::looperController, 127);
    test.render(rate / 2 / block * block, tone);
    test.send(Board::looperController, 127);
    const auto loop = test.render(2 * rate, silence);
    if (looper.knobs[2]->convertFrom0to1(looper.knobs[2]->getValue()) != 2.0f || peak(loop, static_cast<size_t>(rate)) < 0.15f) return 1855;
    test.send(Board::looperStopController, 127);
    if (peak(test.render(rate / 2, silence), 4800) != 0) return 1856;
    test.send(Board::looperController, 127);
    if (peak(test.render(rate / 2, silence), 4800) < 0.15f) return 1857;
    const juce::TemporaryFile saved(".udawpedalboard");
    if (test.board->savePatch(saved.getFile()).isNotEmpty() ||
        test.board->openPatch(saved.getFile()).isNotEmpty()) return 1857;
    test.render(block, silence);
    test.send(Board::looperController, 127);
    if (peak(test.render(block, silence)) != 0) return 1857;
    if (peak(test.render(8 * block, tone)) == 0) return 1857;
    test.send(Board::looperController, 127);
    if (peak(test.render(8 * block, silence), 1024) < 0.10f) return 1857;
    if (!test.board->loadFactoryPatch(0, 0)) return 1857;
    test.clear();
    const auto& newLooper = test.place(0, Pedal::looper);
    test.render(block, silence);
    test.send(Board::looperController, 127);
    return peak(test.render(4 * block, silence)) == 0 &&
        newLooper.knobs[2]->convertFrom0to1(newLooper.knobs[2]->getValue()) == 1.0f ? 0 : 1857;
}

int testExpandedBoard()
{
    Fixture test;
    const auto tone = [](int i) { return 0.22 * std::sin(cycle * 220 * i / rate); };
    const auto& echo = test.place(0, Pedal::pitchEcho);
    test.set(echo.knobs[0], 100);
    test.set(echo.knobs[1], 12);
    test.set(echo.knobs[2], 85);
    test.set(echo.knobs[3], 160);
    const auto shifted = test.render(rate, [&](int i) { return i < 6000 ? tone(i) : 0.0; });
    if (peak(shifted, 8000, 16000) < 0.04f || peak(shifted, 19500, 25000) < 0.015f) return 1893;
    const auto band = [&](int start, int end, double hz) {
        const std::vector<float> part(shifted.begin() + start, shifted.begin() + end);
        return level(part, hz, 0);
    };
    // Two overlapping read heads colour the shifted note. Each repeat must
    // nevertheless move into a higher octave after passing through feedback.
    const auto bandEnergy = [&](int begin, int end, double centre) {
        double e = 0;
        for (int hz = -65; hz <= 65; hz += 5) e += std::pow(band(begin, end, centre + hz), 2);
        return e;
    };
    if (bandEnergy(11000, 14500, 440) < 2 * bandEnergy(11000, 14500, 220) ||
        bandEnergy(20900, 24200, 880) < 2 * bandEnergy(20900, 24200, 440)) return 1893;
    const auto& fuzz = test.place(0, Pedal::biasFuzz);
    test.set(fuzz.knobs[2], 0);
    test.set(fuzz.knobs[3], 0);
    auto oscillation = test.render(rate, silence);
    if (peak(oscillation, rate / 2) < 0.12f || peak(oscillation) > 1.5f) return 1894;
    test.set(fuzz.knobs[2], 90);
    if (peak(test.render(rate / 2, silence), 8000) > 0.001f) return 1894;
    const auto& organ = test.place(0, Pedal::octaveOrgan);
    for (int k = 0; k < 5; ++k) test.set(organ.knobs[k], k == 1 || k == 4 ? 50.0f : 0.0f);
    const auto stops = test.render(rate, tone);
    if (level(stops, 55, 16000) < 0.02 || level(stops, 880, 16000) < 0.02) return 1895;
    const auto& phaser = test.place(0, Pedal::phaser);
    test.set(phaser.knobs[5], 2);
    const auto copy = test.place(1, Pedal::phaser);
    test.board->setExpression(test.board->layout()[1], 5, std::pair{0.1f, 0.9f});
    test.set(copy.knobs[5], 3);
    test.board->selectScene(1);
    juce::MemoryBlock state;
    test.board->getStateInformation(state);
    test.clear();
    test.board->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    if (test.board->value(test.board->layout()[0], 5) != 2 || test.board->value(test.board->layout()[1], 5) != 3)
        return 1896;
    return 0;
}

int testNewBoardSounds()
{
    Fixture test;
    const auto sine = [](double hz, double gain = 0.15) {
        return [=](int i) { return gain * std::sin(cycle * hz * i / rate); };
    };
    const auto render = [&](const auto& source) {
        test.board->reset();
        return test.render(24576, source);
    };

    const auto& sweep = test.place(0, Pedal::railSweep);
    test.set(sweep.knobs[0], 2);
    test.set(sweep.knobs[2], 0);
    test.set(sweep.knobs[3], 0);
    const auto stationary = render(click);
    if (std::abs(stationary[112] - 0.336f) > 0.005f || peak(stationary, 113) > 0.005f) return 1920;
    test.set(sweep.knobs[3], -50);
    const auto feedback = render(click);
    if (std::abs(feedback[208] + 0.168f) > 0.005f || peak(feedback, 2048) > 0.001f) return 1920;

    const auto& bass = test.place(0, Pedal::lowlineDrive);
    test.board->setFineDrives(false);
    for (size_t i : {0, 3, 4}) test.set(bass.knobs[i], 0);
    test.set(bass.knobs[1], 28);
    test.set(bass.knobs[5], 500);
    test.set(bass.knobs[2], 0);
    const auto dry = render(sine(800));
    test.set(bass.knobs[2], 75);
    const auto gritty = render(sine(800));
    const auto low = render(sine(48));
    if (level(dry, 2400, 4096) > 0.001 || level(gritty, 2400, 4096) < 0.02 ||
        std::abs(level(low, 48, 4096) - 0.15) > 0.012 || level(low, 96, 4096) > 0.006) return 1921;

    const auto& mids = test.place(0, Pedal::centerlineBoost);
    test.set(mids.knobs[1], 12);
    test.set(mids.knobs[2], 800);
    test.set(mids.knobs[3], 1);
    if (level(render(sine(800)), 800, 4096) < 0.54 || level(render(sine(160)), 160, 4096) > 0.18) return 1922;

    const auto& relay = test.place(0, Pedal::relayDrive);
    test.set(relay.knobs[1], 20);
    test.set(relay.knobs[3], 9);
    test.set(relay.knobs[5], 0);
    const auto pre = render(sine(400));
    test.set(relay.knobs[5], 1);
    const auto post = render(sine(400));
    if (level(post, 400, 4096) < 1.6 * level(pre, 400, 4096)) return 1923;

    const auto& cab = test.place(0, Pedal::twinCabinet);
    test.set(cab.knobs[2], 100);
    const auto left = render(sine(3600));
    const std::vector<float> right(test.audio.getReadPointer(1), test.audio.getReadPointer(1) + block);
    if (std::abs(level(left, 3600, static_cast<int>(left.size()) - block) - level(right, 3600, 0)) < 0.015 ||
        level(render(sine(13000)), 13000, 4096) > 0.02) return 1924;

    const auto& copy = test.place(1, Pedal::twinCabinet);
    copy.knobs[4]->setValueNotifyingHost(1);
    juce::MemoryBlock current;
    test.board->getStateInformation(current);
    test.clear();
    test.board->setStateInformation(current.getData(), static_cast<int>(current.getSize()));
    const auto slots = test.board->layout();
    if (slots[1].type != static_cast<int>(Pedal::twinCabinet) || slots[0].bank == slots[1].bank ||
        test.board->value(slots[0], 4) != 2 || test.board->value(slots[1], 4) != 3) return 1925;
    return 0;
}

int testNoiseGateVoices()
{
    Fixture test;
    const auto& tailguard = test.place(0, Pedal::tailguardGate);
    test.set(tailguard.knobs[0], -34);
    test.set(tailguard.knobs[2], 150);
    const auto tail = [&](int noteFrames) {
        test.board->reset();
        const auto waveform = [&](int i) { return i < noteFrames ? 0.15 : 0.001; };
        return test.render(noteFrames + 4608, waveform)[static_cast<size_t>(noteFrames + 4096)];
    };
    const auto shortTail = tail(480);
    const auto sustainedTail = tail(14400);
    test.set(tailguard.knobs[3], 1);
    if (sustainedTail < 0.0005f || shortTail > sustainedTail * 0.3f ||
        tail(14400) > sustainedTail * 0.1f) return 1927;

    const auto& boost = test.place(0, Pedal::booster);
    test.set(boost.knobs[0], 24);
    const auto& clearpath = test.place(1, Pedal::clearpathGate);
    test.set(clearpath.knobs[0], -30);
    test.set(clearpath.knobs[1], 12);
    test.set(clearpath.knobs[2], 5);
    test.set(clearpath.knobs[3], -36);
    const auto passage = [](int i) { return i < 2048 ? 0.1 : 0.004; };
    const auto render = [&] {
        test.board->reset();
        return test.render(8192, passage);
    };
    const auto reduced = render();
    if (reduced[2304] < 0.06f || std::abs(reduced.back() - 0.0010048f) > 0.00002f) return 1928;
    test.set(clearpath.knobs[5], 1);
    if (render().back() != 0) return 1928;
    test.set(clearpath.knobs[4], 1);
    if (render().back() < 0.06f) return 1928;
    test.set(clearpath.knobs[4], 0);
    if (render().back() != 0) return 1928;
    return 0;
}

int testPhotoInspiredSounds()
{
    Fixture test;
    const auto sine = [](double hz) { return [hz](int i) { return 0.12 * std::sin(cycle * hz * i / rate); }; };
    const auto render = [&](const auto& source) {
        test.board->reset();
        return test.render(28672, source);
    };
    const auto& preamp = test.place(0, Pedal::ironwoodPreamp);
    test.board->setFineDrives(false);
    const auto normal = level(render(sine(400)), 400, 4096);
    test.set(preamp.knobs[5], 6);
    const auto raised = level(render(sine(400)), 400, 4096);
    if (normal < 0.03 || std::abs(raised / normal - 1.995) > 0.03) return 1930;

    const auto& synth = test.place(0, Pedal::squarefoldSynth);
    for (size_t i = 1; i < 5; ++i) test.set(synth.knobs[i], i == 2 ? 100 : 0);
    const auto octave = render(sine(200));
    if (level(octave, 100, 8192) < 0.07 || level(octave, 200, 8192) > 0.02) return 1931;
    test.set(synth.knobs[2], 0);
    test.set(synth.knobs[4], 100);
    const auto top = render(sine(200));
    if (level(top, 400, 8192) < 0.07 || level(top, 200, 8192) > 0.02) return 1931;

    const auto& spin = test.place(0, Pedal::cabinetSpin);
    test.set(spin.knobs[1], 100);
    test.set(spin.knobs[3], 0);
    test.set(spin.knobs[4], 0);
    const auto close = render(sine(4000));
    test.set(spin.knobs[3], 100);
    const auto far = render(sine(4000));
    const auto difference = std::inner_product(close.begin() + 4096, close.end(), far.begin() + 4096, 0.0,
        std::plus{}, [](float a, float b) { return std::abs(a - b); });
    if (peak(close, 4096) < 0.07 || difference / (close.size() - 4096) < 0.013) return 1932;

    const auto& space = test.place(0, Pedal::breakwaterReverb);
    test.set(space.knobs[0], 60);
    test.set(space.knobs[2], 0);
    const auto immediate = render(impulse);
    test.set(space.knobs[2], 90);
    const auto delayed = render(impulse);
    const auto onset = [](const auto& waveform) {
        return std::find_if(waveform.begin() + 1, waveform.end(), [](float x) { return std::abs(x) > 1.0e-5f; }) -
               waveform.begin();
    };
    const auto firstWet = onset(immediate), delayedWet = onset(delayed);
    const auto wetPeak = peak(immediate, 1);
    const auto tail = test.board->getTailLengthSeconds();
    if (wetPeak < 0.001f || delayedWet - firstWet != 4320 || tail < 5.58)
    {
        std::fprintf(stderr, "Breakwater reverb wet peak %.6f, onset %lld, delayed onset %lld, tail %.4f s\n",
                     static_cast<double>(wetPeak), static_cast<long long>(firstWet), static_cast<long long>(delayedWet), tail);
        return 1933;
    }
    return 0;
}

constexpr std::array inspirationPedals {Pedal::ivoryLift, Pedal::violetSweep, Pedal::blueRelay, Pedal::amberSustain,
                                        Pedal::midnightMotion, Pedal::aquaChorus, Pedal::parallelDrive, Pedal::crimsonOverdrive,
                                        Pedal::goldCascade, Pedal::radioCut};

int testInspirationPedals()
{
    Fixture test;
    test.board->setFineDrives(false);
    const auto silence = [](int) { return 0; };
    const auto guitar = [](int i) {
        return 0.13 * std::sin(cycle * 220 * i / rate) + 0.04 * std::sin(cycle * 959 * i / rate);
    };
    const auto different = [](const auto& a, const auto& b) {
        return std::inner_product(a.begin() + 4096, a.end(), b.begin() + 4096, 0.0, std::plus{},
            [](float l, float r) { return std::abs(l - r); }) / (a.size() - 4096) > 0.001;
    };
    const auto render = [&](auto signal) { test.board->reset(); return test.render(16384, signal); };
    const auto low = [](int i) { return 0.1 * std::sin(cycle * 70 * i / rate); };
    const auto& lift = test.place(0, Pedal::ivoryLift);
    test.set(lift.knobs[5], 1);
    test.set(lift.knobs[3], 0);
    const auto open = render(low);
    test.set(lift.knobs[3], 90);
    const auto tight = render(low);
    if (level(open, 70, 4096) < 0.18 || level(tight, 70, 4096) > 0.26 * level(open, 70, 4096)) return 1950;
    test.set(lift.knobs[0], 12);
    if (different(tight, render(low))) return 1950;
    test.set(lift.knobs[5], 0);
    if (!different(tight, render(low))) return 1950;

    const auto& sweep = test.place(0, Pedal::violetSweep);
    test.set(sweep.knobs[2], 0);
    const auto soft = render(guitar);
    test.set(sweep.knobs[2], 75);
    if (!different(soft, render(guitar))) return 1951;

    const auto& echo = test.place(0, Pedal::blueRelay);
    test.set(echo.knobs[0], 60);
    test.set(echo.knobs[1], 45);
    const auto impulse = [](int i) { return i == 0 ? 0.75f : 0.0f; };
    test.set(echo.knobs[2], 0);
    test.board->reset();
    test.render(512, impulse);
    echo.on->setValueNotifyingHost(0);
    if (peak(test.render(8192, silence)) < 0.03f) return 1952;
    echo.on->setValueNotifyingHost(1);
    const auto echoesOnly = render(impulse);
    test.set(echo.knobs[2], 86);
    const auto withSpace = render(impulse);
    if (peak(echoesOnly, 5100, 6100) > 0.001f || peak(withSpace, 5100, 6100) < 0.0002f) return 1952;

    test.place(0, Pedal::amberSustain);
    const auto fundamental = [](int i) { return 0.2 * std::sin(cycle * 220 * i / rate); };
    for (const auto fine : {false, true})
    {
        test.board->setFineDrives(fine);
        render(fundamental);
        test.send(Board::feedbackController, 127);
        test.render(512, fundamental);
        const auto held = test.render(16384, silence);
        test.send(Board::feedbackController, 0);
        const auto released = test.render(16384, silence);
        if (peak(held, 8192) < 0.025f || peak(released, 12288) > 0.002f) return 1953;
    }

    const auto& mod = test.place(0, Pedal::midnightMotion);
    std::vector<float> previous;
    for (int mode = 0; mode < 6; ++mode)
    {
        test.set(mod.knobs[3], static_cast<float>(mode));
        const auto wave = render(guitar);
        if (!std::all_of(wave.begin(), wave.end(), [](float sample) { return std::isfinite(sample); }) ||
            peak(wave) > 1 || (!previous.empty() && !different(wave, previous))) return 1954;
        previous = wave;
    }
    test.set(mod.knobs[2], 100);
    if (!different(previous, render(guitar))) return 1954;

    const auto& chorus = test.place(0, Pedal::aquaChorus);
    test.set(chorus.knobs[3], -12);
    const auto lean = render(guitar);
    test.set(chorus.knobs[3], 12);
    if (!different(lean, render(guitar))) return 1955;

    const auto& parallel = test.place(0, Pedal::parallelDrive);
    test.set(parallel.knobs[3], 0);
    const auto dirty = render(guitar);
    test.set(parallel.knobs[3], 100);
    const auto clean = render(guitar);
    test.set(parallel.knobs[1], 0);
    test.set(parallel.knobs[2], 0);
    if (!different(dirty, clean) || different(clean, render(guitar))) return 1956;

    test.clear();
    for (size_t i = 0; i < inspirationPedals.size(); ++i) test.place(i, inspirationPedals[i]);
    juce::MemoryBlock state;
    test.board->getStateInformation(state);
    test.clear();
    test.board->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    for (size_t i = 0; i < inspirationPedals.size(); ++i)
        if (test.board->layout()[i].type != static_cast<int>(inspirationPedals[i])) return 1957;

    const std::unique_ptr<juce::AudioProcessorEditor> editor(test.board->createEditor());
    auto* library = editor->findChildWithID("pedal-library");
    auto* search = library ? dynamic_cast<juce::TextEditor*>(library->findChildWithID("pedal-library-search")) : nullptr;
    if (!search) return 1958;
    const auto shows = [&](auto&& self, const juce::Component& parent, juce::StringRef name) -> bool {
        if (parent.getTitle() == name && parent.isVisible()) return true;
        for (auto* child : parent.getChildren())
            if (self(self, *child, name)) return true;
        return false;
    };
    const auto find = [&](juce::String query, Pedal pedal) {
        search->setText(query, false);
        search->onTextChange();
        return shows(shows, *library, Board::names[static_cast<size_t>(pedal)]);
    };
    for (const auto pedal : inspirationPedals)
        if (!find(Board::names[static_cast<size_t>(pedal)], pedal) ||
            !find(studio::pedalReference(pedal).model, pedal)) return 1958;
    if (!find("DF2", Pedal::amberSustain) || !find("OCD", Pedal::openDrive) || !find("NS-2", Pedal::gate) ||
        !find("ND-1 Nova Delay", Pedal::delay) || !find("BigSky", Pedal::reverb) ||
        !find("Xotic SP", Pedal::compressor) || !find("Peterson", Pedal::tuner) ||
        !find("Pugilist", Pedal::goldCascade) || !find("LF7", Pedal::radioCut) || !find("LF-7", Pedal::radioCut)) return 1958;
    return 0;
}

int testCrimsonOverdrive()
{
    Fixture test;
    const auto& drive = test.place(0, Pedal::crimsonOverdrive);
    const auto tone = [](int sample) { return 0.12 * std::sin(cycle * 220 * sample / rate); };
    const auto play = [&](float boost, float target, float voice) {
        test.set(drive.knobs[6], voice);
        test.set(drive.knobs[7], target);
        test.set(drive.knobs[8], boost);
        test.board->reset();
        return test.render(32768, tone);
    };
    for (bool fine : {false, true})
    {
        test.board->setFineDrives(fine);
        const auto plain = play(0, 0, 0);
        const auto louder = play(1, 0, 0);
        const auto driven = play(1, 1, 0);
        const auto thick = play(0, 0, 1);
        constexpr int settled = 12288;
        const auto main = level(plain, 220, settled);
        const auto relativeThird = [&](const auto& audio) { return level(audio, 660, settled) / level(audio, 220, settled); };
        if (main < 0.05 || std::abs(level(louder, 220, settled) / main - std::pow(10.0, 0.25)) > 0.03 ||
            std::abs(relativeThird(louder) - relativeThird(plain)) > 0.001 ||
            relativeThird(driven) < relativeThird(plain) * 1.5 ||
            std::abs(level(thick, 220, settled) - main) < 0.015) return 1959;
    }

    const auto& copy = test.place(1, Pedal::crimsonOverdrive);
    drive.knobs[8]->setValueNotifyingHost(1);
    copy.knobs[7]->setValueNotifyingHost(1);
    juce::MemoryBlock state;
    test.board->getStateInformation(state);
    test.clear();
    test.board->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    const auto restored = test.board->layout();
    if (restored[0].type != static_cast<int>(Pedal::crimsonOverdrive) || restored[1].type != restored[0].type ||
        restored[1].bank == restored[0].bank || test.board->value(restored[0], 8) != 1 ||
        test.board->value(restored[1], 7) != 1 || test.board->value(restored[1], 8) != 0) return 1959;
    return 0;
}

int testGoldCascadeAndRadioCut()
{
    Fixture test;
    constexpr int frames = 16384, settled = 4096;
    const auto render = [&](auto signal) { test.board->reset(); return test.render(frames, signal); };
    const auto signal = [](int frame) {
        return 0.07 * std::sin(cycle * 150 * frame / rate) + 0.07 * std::sin(cycle * 1250 * frame / rate)
            + 0.055 * std::sin(cycle * 6500 * frame / rate);
    };
    const auto difference = [](const auto& left, const auto& right) {
        return std::inner_product(left.begin() + settled, left.end(), right.begin() + settled, 0.0,
            std::plus{}, [](float a, float b) { return std::abs(a - b); }) / (frames - settled);
    };
    for (const auto fine : {false, true})
    {
        test.board->setFineDrives(fine);
        const auto& gold = test.place(0, Pedal::goldCascade);
        test.set(gold.knobs[6], 0);
        test.set(gold.knobs[7], 0);
        test.set(gold.knobs[4], 0);
        const auto left = render(signal);
        test.set(gold.knobs[2], 34);
        const auto stageLeak = difference(left, render(signal));
        test.set(gold.knobs[4], 100);
        const auto right = render(signal);
        const auto stageDifference = difference(left, right);
        test.set(gold.knobs[6], 1);
        test.set(gold.knobs[4], 0);
        const auto series = render(signal);
        test.set(gold.knobs[4], 100);
        const auto seriesDifference = difference(series, right);
        const auto blendLeak = difference(series, render(signal));
        test.set(gold.knobs[7], 1);
        const auto bassRatio = level(render(signal), 150, settled) / std::max(1.0e-8, level(series, 150, settled));
        if (stageLeak > 1.0e-6 || stageDifference < 0.02 || seriesDifference < 0.005 || blendLeak > 1.0e-6 || bassRatio < 1.2)
        {
            std::fprintf(stderr, "Gold Cascade (%s): stage leak %.8f, stage difference %.5f, series difference %.5f, blend leak %.8f, bass ratio %.3f.\n",
                fine ? "oversampled" : "standard", stageLeak, stageDifference, seriesDifference, blendLeak, bassRatio);
            return 1960;
        }

        const auto& radio = test.place(0, Pedal::radioCut);
        test.set(radio.knobs[0], 0);
        test.set(radio.knobs[1], 80);
        test.set(radio.knobs[2], 10000);
        test.set(radio.knobs[4], 0);
        const auto wide = render(signal);
        test.set(radio.knobs[1], 800);
        test.set(radio.knobs[2], 1450);
        const auto narrow = render(signal);
        const auto lowRatio = level(narrow, 150, settled) / std::max(1.0e-8, level(wide, 150, settled));
        const auto highRatio = level(narrow, 6500, settled) / std::max(1.0e-8, level(wide, 6500, settled));
        const auto mids = level(narrow, 1250, settled);
        if (lowRatio > 0.10 || highRatio > 0.15 || mids < 0.035)
        {
            std::fprintf(stderr, "Radio Cut (%s): low ratio %.4f, high ratio %.4f, mid level %.4f.\n",
                fine ? "oversampled" : "standard", lowRatio, highRatio, mids);
            return 1961;
        }
        test.set(radio.knobs[0], 20);
        const auto driven = render(signal);
        test.set(radio.knobs[4], 1);
        const auto drums = render(signal);
        test.set(radio.knobs[4], 2);
        const auto mic = render(signal);
        if (difference(narrow, driven) < 0.05 || difference(driven, drums) < 0.02 ||
            difference(drums, mic) < 0.025 ||
            !std::all_of(mic.begin(), mic.end(), [](float sample) { return std::isfinite(sample) && std::abs(sample) < 2; }))
            return 1961;
    }
    return 0;
}

int testNewSingleEffects()
{
    Fixture test;
    test.board->setFineDrives(false);
    const auto guitar = [](int i) {
        return .15f * std::sin(cycle * 139 * i / rate) + .07f * std::sin(cycle * 851 * i / rate);
    };
    const auto render = [&] { test.board->reset(); return test.render(48000, guitar); };
    const auto different = [](const auto& a, const auto& b) {
        return std::inner_product(a.begin() + 4096, a.end(), b.begin() + 4096, 0.0, std::plus{},
            [](float l, float r) { return std::abs(l - r); }) > .3;
    };
    const auto pilot = render();
    constexpr std::array types {Pedal::hushGate, Pedal::contourComp, Pedal::graniteDrive, Pedal::tideChorus,
        Pedal::prismFlange, Pedal::cascadePhase, Pedal::signalDelay, Pedal::glimmerReverb, Pedal::envelopeTremolo};
    for (const auto type : types)
    {
        const auto& pedal = test.place(0, type);
        if (type == Pedal::hushGate)
        {
            test.set(pedal.knobs[0], -38);
            test.set(pedal.knobs[1], 80);
            test.board->reset();
            const auto burst = test.render(48000, [&](int frame) { return (frame < 4096 ? 1.f : .025f) * guitar(frame); });
            const auto loud = peak(burst, 1024, 4096), quiet = peak(burst, 36000);
            if (loud < .1f || quiet > .0002f)
            {
                std::fprintf(stderr, "Hush Gate peaks: %.6f loud, %.6f quiet.\n", loud, quiet);
                return 1963;
            }
            continue;
        }
        const auto original = render();
        if (!different(original, pilot) || !std::all_of(original.begin(), original.end(), [](float value) {
                return std::isfinite(value) && std::abs(value) < 3;
            }))
        {
            std::fprintf(stderr, "%s did not produce the expected output.\n", Board::names[static_cast<size_t>(type)]);
            return 1963;
        }
        auto* changed = pedal.knobs.back();
        changed->setValueNotifyingHost(changed->getValue() < .5f ? 1.f : 0.f);
        if (!different(original, render()))
        {
            std::fprintf(stderr, "%s did not respond to a mode change.\n", Board::names[static_cast<size_t>(type)]);
            return 1964;
        }
    }
    const auto& delay = test.place(0, Pedal::signalDelay);
    if (!delay.sync) return 1965;
    test.set(delay.sync, 4);
    test.place(1, Pedal::signalDelay);
    const auto layout = test.board->layout();
    if (layout[1].bank == layout[0].bank) return 1965;
    juce::MemoryBlock saved;
    test.board->getStateInformation(saved);
    test.clear();
    test.board->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    const auto restored = test.board->layout();
    for (size_t i = 0; i < layout.size(); ++i)
        if (restored[i].type != layout[i].type || restored[i].bank != layout[i].bank) return 1965;
    if (delay.sync->getIndex() != 4) return 1965;
    return 0;
}

int testOlderPedalScenes()
{
    Fixture test;
    for (int version : {15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25})
    {
        test.clear();
        test.place(0, Pedal::phaser);
        test.place(1, Pedal::phaser);
        const auto order = test.board->layout();
        const auto& copy = test.board->controls(order[1]);
        copy.knobs[5]->setValueNotifyingHost(1);
        const auto firstNew = version == 15 ? Pedal::pitchEcho : version == 16 ? Pedal::graphicEq :
                              version == 17 ? Pedal::vintageFuzz : version == 18 ? Pedal::glassforgeDrive :
                              version == 19 ? Pedal::railSweep : version == 20 ? Pedal::tailguardGate :
                              version == 21 ? Pedal::ironwoodPreamp : version == 22 ? Pedal::ivoryLift :
                              version == 23 ? Pedal::crimsonOverdrive : version == 24 ? Pedal::goldCascade : Pedal::hushGate;
        const int count = test.board->pedals[static_cast<size_t>(firstNew)].on->getParameterIndex();
        const auto oldBank = [&](int bank) { return bank < static_cast<int>(Board::pedalCount) ? bank :
            bank - static_cast<int>(Board::pedalCount) + static_cast<int>(firstNew); };
        const auto& params = test.board->getParameters();
        juce::MemoryBlock bytes;
        {
            juce::MemoryOutputStream out(bytes, false);
            out.writeInt(version);
            for (int i = 0; i < count; ++i) out.writeFloat(params[i]->getValue());
            for (const auto& item : order) { out.writeInt(item.type); out.writeInt(oldBank(item.bank)); }
            out.writeInt(0);
            for (size_t i = 0; i < Board::expressionCount; ++i)
            {
                out.writeInt(i == 0 ? oldBank(order[1].bank) : -1); out.writeInt(0);
                out.writeFloat(0); out.writeFloat(1);
            }
            out.writeInt(1); out.writeInt(1);
            for (int i = 0; i < count; ++i)
                out.writeFloat(i == copy.knobs[0]->getParameterIndex() ? 0.25f : params[i]->getValue());
        }
        test.clear();
        test.board->setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));
        const auto restored = test.board->layout()[1];
        if (restored.bank != order[1].bank || test.board->expressions()[0].bank != restored.bank) return 1901;
        test.board->selectScene(0);
        if (std::abs(test.board->controls(restored).knobs[0]->getValue() - 0.25f) > 0.001f ||
            test.board->value(restored, 5) != (version == 15 ? 0 : 3)) return 1901;
    }
    return 0;
}

int testToneModes()
{
    Fixture test;
    const auto tone = [](int frame) { return 0.12 * std::sin(cycle * 400 * frame / rate); };
    const auto& eq = test.place(0, Pedal::graphicEq);
    test.set(eq.knobs[2], 12);
    if (level(test.render(rate / 2, tone), 400, 4000) < 0.43) return 1897;
    const auto& second = test.place(1, Pedal::graphicEq);
    test.set(second.knobs[7], 0); // Copied controls are normalized. Zero is -15 dB.
    if (level(test.render(rate / 2, tone), 400, 4000) > 0.11) return 1897;
    juce::MemoryBlock saved;
    test.board->getStateInformation(saved);
    test.clear();
    test.board->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    if (test.board->value(test.board->layout()[1], 7) != -15) return 1897;
    test.clear();
    const auto& chorus = test.place(0, Pedal::triChorus);
    test.set(chorus.knobs[1], 0);
    test.set(chorus.knobs[3], 100);
    test.render(4096, silence); // Let the board finish its click-free pedal change before measuring taps.
    const auto taps = test.render(2048, impulse);
    if (taps[576] < 0.24 || taps[864] < 0.24 || taps[1152] < 0.24) return 1898;
    const auto& pitch = test.place(0, Pedal::dualPitch);
    test.set(pitch.knobs[0], 0);
    test.set(pitch.knobs[1], -12);
    test.set(pitch.knobs[3], 7);
    const auto harmony = test.render(rate, tone);
    if (level(harmony, 200, 16000) < 0.012 || level(harmony, 400 * std::exp2(7.0/12), 16000) < 0.012) return 1899;
    return 0;
}

int testLooperDirections()
{
    for (int mode = 0; mode < 4; ++mode)
    {
        studio::PedalboardLooper looper;
        looper.allocate(8000);
        constexpr int frames = 2048;
        juce::AudioBuffer<float> loop(2, frames);
        loop.clear();
        for (int i = 0; i < frames; ++i)
            loop.setSample(0, i, i >= 100 && i < 400 ? 0.2f : i >= 1200 && i < 1500 ? 0.7f : 0.0f);
        looper.process(loop, studio::PedalboardLooper::recording, 1, 1);
        juce::AudioBuffer<float> end(2, 1);
        end.clear();
        looper.process(end, studio::PedalboardLooper::stopped, 1, 1);
        const int stretch = mode >= 2 ? 2 : 1;
        juce::AudioBuffer<float> played(2, frames * stretch);
        played.clear();
        looper.process(played, studio::PedalboardLooper::playing, 1, 1, mode);
        const auto mapped = [=](int i) { return stretch * (mode % 2 == 1 ? frames - i - 1 : i); };
        if (std::abs(played.getSample(0, mapped(275)) - 0.2f) > 0.005f ||
            std::abs(played.getSample(0, mapped(1400)) - 0.7f) > 0.005f ||
            played.getMagnitude(1, 0, played.getNumSamples()) != 0) return 1900;
    }
    return 0;
}

int testClassicPedals()
{
    Fixture test;
    const auto tone = [](int i) { return 0.18 * std::sin(cycle * 375 * i / rate); };
    const auto difference = [](const auto& a, const auto& b) {
        double sum = 0;
        for (size_t i = 4096; i < a.size(); ++i) sum += std::abs(a[i] - b[i]);
        return sum / (a.size() - 4096);
    };
    const auto compare = [&](Pedal type, int knob, float left, float right) {
        const auto& pedal = test.place(0, type);
        test.set(pedal.knobs[knob], left);
        const auto a = test.render(8192, tone);
        test.set(pedal.knobs[knob], right);
        const auto b = test.render(8192, tone);
        return peak(a) < 4 && peak(b) < 4 && difference(a, b) > 0.003;
    };
    if (!compare(Pedal::vintageFuzz, 3, 0, 1) || !compare(Pedal::twinDrive, 5, 0, 3) ||
        !compare(Pedal::spectrumDrive, 2, 0, 100) || !compare(Pedal::openDrive, 3, 0, 1) ||
        !compare(Pedal::vintageBoost, 2, 0, 1) || !compare(Pedal::wah, 5, 0, 1)) return 1903;
    const auto& filter = test.place(0, Pedal::envelopeFilter);
    test.set(filter.knobs[4], 0);
    const auto low = test.render(rate / 2, tone);
    test.set(filter.knobs[4], 2);
    const auto high = test.render(rate / 2, tone);
    if (!(level(low, 375, 8192) > 4 * level(high, 375, 8192))) return 1904;
    const auto& comp = test.place(0, Pedal::fetComp);
    test.set(comp.knobs[1], 0);
    test.set(comp.knobs[5], 3);
    const auto quiet = test.render(rate / 2, [&](int i) { return 0.1 * tone(i); });
    const auto compressed = test.render(rate / 2, tone);
    const auto ratio = level(compressed, 375, 12000) / level(quiet, 375, 12000);
    if (!(ratio > 1 && ratio < 3)) return 1905;
    const auto& trem = test.place(0, Pedal::opticalTrem);
    test.set(trem.knobs[0], 4);
    test.set(trem.knobs[1], 95);
    const auto pulse = test.render(rate, tone);
    if (level(pulse, 379, 0) < 0.02 || level(pulse, 371, 0) < 0.02) return 1906;
    return 0;
}

int testGlassforgeDrive()
{
    Fixture test;
    test.board->setFineDrives(false);
    const auto& pedal = test.place(0, Pedal::glassforgeDrive);
    test.set(pedal.knobs[0], 65);
    test.set(pedal.knobs[2], 12);
    const auto guitar = [](int i) { return 0.18 * std::sin(cycle * 375 * i / rate); };
    const auto render = [&](float boost, float amp) {
        test.set(pedal.knobs[4], boost);
        test.set(pedal.knobs[5], amp);
        return test.render(8192, guitar);
    };
    const auto bypass = render(0, 0);
    const auto round = render(1, 0);
    const auto open = render(2, 0);
    const auto glass = render(0, 1);
    const auto bloom = render(0, 2);
    const auto stack = render(2, 2);
    const auto distinct = [](const auto& a, const auto& b) {
        auto sum = 0.0;
        for (size_t i = 4096; i < a.size(); ++i) sum += std::abs(a[i] - b[i]);
        return sum / (a.size() - 4096) > 0.01;
    };
    if (std::abs(level(bypass, 375, 4096) - 0.18) > 0.0001 ||
        !distinct(round, bypass) || !distinct(round, open) ||
        !distinct(glass, bypass) || !distinct(glass, bloom) || !distinct(stack, bloom) ||
        !std::all_of(stack.begin(), stack.end(), [](float x) { return std::isfinite(x); }))
        return 1909;

    juce::MemoryBlock saved;
    test.board->getStateInformation(saved);
    test.clear();
    test.board->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    const auto restored = test.board->layout()[0];
    if (restored.type != static_cast<int>(Pedal::glassforgeDrive) ||
        test.board->value(restored, 4) != 2 || test.board->value(restored, 5) != 2)
        return 1909;

    test.board->setFineDrives(true);
    const auto latency = test.board->getLatencySamples();
    test.set(pedal.knobs[4], 0);
    test.set(pedal.knobs[5], 0);
    test.render(4096, silence);
    const auto dry = test.render(4096, impulse);
    return latency > 0 && latency < 64 && dry[static_cast<size_t>(latency)] == 0.8f ? 0 : 1909;
}

int testRecentFactoryPatches()
{
    Fixture test;
    for (const int sampleRate : {44100, 48000, 96000})
    {
        test.board->prepareToPlay(sampleRate, block);
        for (size_t style = 0; style < studio::pedalboardFactoryStyles.size(); ++style)
        {
            const auto& group = studio::pedalboardFactoryStyles[style];
            for (size_t index = 0; index < group.patches.size(); ++index)
            {
                const auto& patch = group.patches[index];
                if (std::none_of(patch.pedals.begin(), patch.pedals.end(), [](const auto& pedal) {
                    return pedal.type >= Pedal::pitchEcho || (pedal.type == Pedal::wah && pedal.count == 6);
                })) continue;
                if (!test.board->loadFactoryPatch(style, index)) return 1907;
                test.board->reset();
                const auto output = test.render(sampleRate / 4, [sampleRate](int i) {
                    const auto phase = cycle * 110 * i / sampleRate;
                    const auto pluck = std::exp(-5.0 * (i % (sampleRate / 9)) / sampleRate);
                    return pluck * (0.17 * std::sin(phase) + 0.07 * std::sin(2 * phase) + 0.04 * std::sin(3 * phase));
                });
                if (!std::all_of(output.begin(), output.end(), [](float value) { return std::isfinite(value); }) ||
                    peak(output, 4096) < 0.005f || peak(output) > 2.0f)
                {
                    std::fprintf(stderr, "Unexpected factory patch output for %s at %d Hz.\n", patch.name, sampleRate);
                    return 1907;
                }
            }
        }
    }
    return 0;
}

int testSongPatchRouting()
{
    Fixture test;
    const auto loadBoard = [&](const char* name, bool firstInsert) {
        const auto items = studio::guitarPatches;
        const auto found = std::find_if(items.begin(), items.end(), [&](const auto& patch) {
            return std::string_view(patch.name).starts_with(name);
        });
        if (found == items.end()) return false;
        const auto track = studio::builtInGuitarPatch(studio::guitarPatchPresetBase + static_cast<int>(found - items.begin()), false);
        if (track.plugins.empty()) return false;
        const auto& slot = firstInsert ? track.plugins.front() : track.plugins.back();
        if (!slot.savedState || !slot.description.contains(studio::SoundMeadow::id)) return false;
        test.clear();
        test.board->setStateInformation(slot.savedState->getData(), static_cast<int>(slot.savedState->getSize()));
        return true;
    };

    if (!loadBoard("Dotted Eighth Chime", false)) return 1908;
    const auto delay = test.board->layout()[0];
    if (delay.type != static_cast<int>(Pedal::delay) || test.board->tempoSource->getIndex() != 0 ||
        test.board->controls(delay).sync->getIndex() != 8) return 1908;

    if (!loadBoard("Twin Tremolo Drift", false)) return 1908;
    const auto splitBoard = test.board->layout();
    const auto routing = Board::routing(splitBoard);
    const auto left = splitBoard[1], right = splitBoard[Board::slotCount + 1];
    if (routing.split != 0 || routing.mix != 2 || test.board->value(splitBoard[0], 0) != 1 ||
        left.type != static_cast<int>(Pedal::tremolo) || right.type != left.type ||
        test.board->value(left, 0) == test.board->value(right, 0)) return 1908;

    if (!loadBoard("Octave Jump Lead", true)) return 1908;
    const auto pitch = test.board->layout()[0];
    if (pitch.type != static_cast<int>(Pedal::expressionPitch) || test.board->value(pitch, 1) != 5) return 1908;

    if (!loadBoard("Brown Flange Lead", true) || test.board->layout()[0].type != static_cast<int>(Pedal::flanger))
        return 1908;
    if (!loadBoard("Brown Flange Lead", false)) return 1908;
    const auto tape = test.board->layout()[0];
    if (tape.type != static_cast<int>(Pedal::delay) || test.board->value(tape, 3) != 2) return 1908;

    if (!loadBoard("Relentless Fuzz Bass", false)) return 1908;
    const auto bass = test.board->layout();
    const auto bassRouter = Board::routing(bass);
    if (bassRouter.split != 0 || bassRouter.mix != 2 || test.board->value(bass[0], 1) != 1 ||
        bass[1].type != static_cast<int>(Pedal::bassLimit) ||
        bass[Board::slotCount + 1].type != static_cast<int>(Pedal::sustainFuzz)) return 1908;
    const auto notes = test.render(rate / 2, [](int i) {
        const auto phase = cycle * i / rate;
        return 0.12 * std::sin(82 * phase) + 0.07 * std::sin(740 * phase);
    });
    return level(notes, 82, 8192) > 0.075 ? 0 : 1908;
}

int testPedalHover()
{
    const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_PEDALBOARD_ZOOM_SCREENSHOTS", {});
    const auto folder = juce::File::isAbsolutePath(path) ? juce::File(path) : juce::File{};
    if (folder != juce::File{} && folder.createDirectory().failed()) return 1943;
    Fixture test;
    test.place(0, Pedal::blues);
    test.place(1, Pedal::graphicEq);
    std::unique_ptr<juce::AudioProcessorEditor> editor(test.board->createEditor());
    editor->setVisible(true);
    const auto before = test.board->capturePatch();
    if (!studio::PedalboardZoomTest::check(static_cast<studio::GuitarPedalboardEditor&>(*editor), folder))
        return 1943;
    return test.board->capturePatch() == before ? 0 : 1943;
}

int captureCoveragePreview()
{
    const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_PEDALBOARD_COVERAGE_SCREENSHOTS", {});
    if (!juce::File::isAbsolutePath(path)) return 0;
    const juce::File folder(path);
    if (folder.createDirectory().failed()) return 1902;
    Fixture test;
    const std::array models {Pedal::tuner, Pedal::pitchEcho, Pedal::biasFuzz, Pedal::octaveOrgan,
                             Pedal::graphicEq, Pedal::triChorus, Pedal::dualPitch, Pedal::phaser,
                             Pedal::looper, Pedal::tapeHeads, Pedal::compressor, Pedal::reverb};
    for (size_t i = 0; i < models.size(); ++i) test.place(i, models[i]);
    const auto layout = test.board->layout();
    const auto& tuner = test.board->controls(layout[0]);
    tuner.on->setValueNotifyingHost(1);
    test.set(tuner.knobs[1], 1);
    test.set(test.board->controls(layout[7]).knobs[5], 2);
    test.set(test.board->controls(layout[8]).knobs[3], 1);
    std::unique_ptr<juce::AudioProcessorEditor> editor(test.board->createEditor());
    const auto expand = [&](auto&& self, juce::Component& parent) -> void {
        for (auto* child : parent.getChildren())
        {
            if (auto* button = dynamic_cast<juce::TextButton*>(child); button && button->getTitle() == "Details")
                button->setToggleState(true, juce::sendNotificationSync);
            self(self, *child);
        }
    };
    expand(expand, *editor);
    test.render(8192, [](int frame) {
        constexpr std::array cents {-18, 0, 12, 0, -15, 0};
        double chord = 0;
        for (size_t s = 0; s < cents.size(); ++s)
        {
            const auto hz = 440 * std::exp2((studio::PitchTuner::openGuitarNotes[s] - 69 + cents[s] / 100.0) / 12);
            chord += 0.09 * std::sin(cycle * hz * frame / rate);
        }
        return chord;
    });
    static_cast<studio::GuitarPedalboardEditor&>(*editor).refreshDisplays();
    const auto save = [&](const char* name, juce::Rectangle<int> area, float scale) {
        auto file = folder.getChildFile(name).createOutputStream();
        return file && file->setPosition(0) && file->truncate().wasOk() &&
               juce::PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(area, true, scale), *file);
    };
    const auto strip = [&](int first, int last) {
        const auto bounds = [&](int i) { return editor->findChildWithID("pedal-slot-" + juce::String(i))->getBounds(); };
        return bounds(first).getUnion(bounds(last)).expanded(4).getIntersection(editor->getLocalBounds());
    };
    if (!save("Guitar Pedalboard.png", editor->getLocalBounds(), 1) ||
        !save("Tuner and feedback pedals.png", strip(0, 3), 1.5f) ||
        !save("EQ chorus pitch and playback.png", strip(4, 8), 1.5f)) return 1902;

    editor.reset();
    test.clear();
    constexpr std::array classics {Pedal::vintageFuzz, Pedal::twinDrive, Pedal::spectrumDrive, Pedal::openDrive,
                                  Pedal::vintageBoost, Pedal::envelopeFilter, Pedal::fetComp, Pedal::opticalTrem, Pedal::wah};
    for (size_t i = 0; i < classics.size(); ++i) test.place(i, classics[i]);
    test.set(test.board->controls(test.board->layout()[8]).knobs[5], 1);
    editor.reset(test.board->createEditor());
    expand(expand, *editor);
    if (!save("Classic guitar pedals.png", editor->getLocalBounds(), 1) ||
        !save("Classic drives and fuzz.png", strip(0, 4), 1.5f) ||
        !save("Envelope compression tremolo and wah.png", strip(5, 8), 1.5f)) return 1902;

    editor.reset();
    test.clear();
    constexpr std::array newPedals {Pedal::railSweep, Pedal::lowlineDrive, Pedal::centerlineBoost,
                                    Pedal::relayDrive, Pedal::twinCabinet};
    for (size_t i = 0; i < newPedals.size(); ++i) test.place(i, newPedals[i]);
    editor.reset(test.board->createEditor());
    expand(expand, *editor);
    if (!save("New guitar pedals.png", strip(0, 4), 1.5f)) return 1902;

    editor->setVisible(true);
    const auto slot = editor->findChildWithID("pedal-slot-0")->getBounds();
    const auto anchor = slot.getCentre().withY(slot.getBottom() - 8);
    auto* pedalTip = dynamic_cast<juce::TooltipClient*>(editor->getComponentAt(anchor));
    if (!pedalTip) return 1902;
    for (auto* child : editor->getChildren())
        if (auto* tip = dynamic_cast<juce::TooltipWindow*>(child))
        {
            tip->displayTip(editor->localPointToGlobal(anchor), pedalTip->getTooltip());
            const auto row = slot.getUnion(tip->getBounds()).expanded(10).getIntersection(editor->getLocalBounds());
            if (!save("Pedal description.png", row, 1.5f)) return 1902;
            tip->hideTip();
            break;
        }

    editor.reset();
    test.clear();
    test.place(0, Pedal::tailguardGate);
    test.place(1, Pedal::clearpathGate);
    editor.reset(test.board->createEditor());
    auto* library = editor->findChildWithID("pedal-library");
    auto* search = library ? dynamic_cast<juce::TextEditor*>(library->findChildWithID("pedal-library-search")) : nullptr;
    if (!search) return 1902;
    search->setText("noise gate", false);
    search->onTextChange();
    if (!save("Pedal search.png", library->getBounds(), 1) ||
        !save("Noise gate pedals.png", strip(0, 1), 1.5f)) return 1902;

    editor.reset();
    test.clear();
    constexpr std::array photoPedals {Pedal::ironwoodPreamp, Pedal::squarefoldSynth, Pedal::cabinetSpin, Pedal::breakwaterReverb};
    for (size_t i = 0; i < photoPedals.size(); ++i) test.place(i, photoPedals[i]);
    editor.reset(test.board->createEditor());
    if (!save("New pedal collection.png", strip(0, 3), 1.5f)) return 1902;
    editor.reset();
    test.clear();
    for (size_t i = 0; i < inspirationPedals.size(); ++i) test.place(i, inspirationPedals[i]);
    editor.reset(test.board->createEditor());
    const auto position = [](Pedal pedal) {
        return static_cast<size_t>(std::find(inspirationPedals.begin(), inspirationPedals.end(), pedal) - inspirationPedals.begin());
    };
    const auto crimson = position(Pedal::crimsonOverdrive);
    const auto cascade = position(Pedal::goldCascade);
    const auto radio = position(Pedal::radioCut);
    return save("Pedal inspirations.png", strip(0, inspirationPedals.size() - 1), 1.5f) &&
           save("Crimson Overdrive.png", strip(crimson, crimson), 2.0f) &&
           save("Gold Cascade and Radio Cut.png", strip(cascade, radio), 2.0f) ? 0 : 1902;
}

int testSoundMeadowLayout()
{
    Fixture original;
    constexpr std::array pedals {Pedal::slicer, Pedal::distortion, Pedal::chorus, Pedal::delay, Pedal::reverb, Pedal::compressor,
                                 Pedal::midDrive, Pedal::phaser, Pedal::flanger, Pedal::tremolo, Pedal::tuner, Pedal::graphicEq};
    static_assert(pedals.size() == Board::slotCount);
    for (size_t i = 0; i < pedals.size(); ++i) original.place(i, pedals[i]);
    const auto saved = original.board->capturePatch();
    auto ivory = std::make_unique<studio::SoundMeadow>();
    ivory->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    if (ivory->capturePatch() != saved) return 1962;

    const std::unique_ptr<juce::AudioProcessorEditor> regularEditor(original.board->createEditor());
    std::unique_ptr<juce::AudioProcessorEditor> ivoryEditor(ivory->createEditor());
    studio::addPluginAbout(*ivoryEditor, {"uDAW Sound Meadow Pedalboard", "1.0.5", "uDAW", "VST3", false});
    auto& regular = static_cast<studio::GuitarPedalboardEditor&>(*regularEditor);
    auto& coast = static_cast<studio::GuitarPedalboardEditor&>(*ivoryEditor);
    if (!studio::PedalboardZoomTest::checkIvoryLayout(regular, coast)) return 1962;

    auto* library = coast.findChildWithID("pedal-library");
    auto* tabs = library ? dynamic_cast<juce::TabbedButtonBar*>(library->findChildWithID("pedal-library-tabs")) : nullptr;
    if (!tabs) return 1962;
    const auto names = tabs->getTabNames();
    const auto chorus = names.indexOf(studio::tr("Chorus & vibrato"));
    const auto sweep = names.indexOf(studio::tr("Sweep & tremolo"));
    if (chorus < 0 || sweep != chorus + 1) return 1962;
    auto* tiles = dynamic_cast<juce::Viewport*>(library->findChildWithID("pedal-library-viewport"));
    auto* catalogue = tiles ? tiles->getViewedComponent() : nullptr;
    auto* chorusPedal = catalogue ? catalogue->findChildWithID("pedal-palette-" + juce::String(static_cast<int>(Pedal::aquaChorus))) : nullptr;
    auto* slicerPedal = catalogue ? catalogue->findChildWithID("pedal-palette-" + juce::String(static_cast<int>(Pedal::slicer))) : nullptr;
    if (!chorusPedal || !slicerPedal) return 1962;
    tabs->setCurrentTabIndex(chorus);
    if (!chorusPedal->isVisible() || slicerPedal->isVisible()) return 1962;
    tabs->setCurrentTabIndex(sweep);
    if (chorusPedal->isVisible() || !slicerPedal->isVisible()) return 1962;

    const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_PEDALBOARD_COVERAGE_SCREENSHOTS", {});
    const auto folder = juce::File::isAbsolutePath(path) ? juce::File(path) : juce::File{};
    if (folder != juce::File{} && folder.createDirectory().failed()) return 1962;
    if (!studio::PedalboardZoomTest::checkIvoryControls(coast, folder) ||
        !studio::PedalboardZoomTest::auditIvoryKnobs(coast, folder)) return 1963;
    ivoryEditor.reset();
    ivoryEditor.reset(ivory->createEditor());
    auto& reopened = static_cast<studio::GuitarPedalboardEditor&>(*ivoryEditor);
    if (!studio::PedalboardZoomTest::checkIvoryAccept(reopened)) return 1964;
    ivoryEditor.reset();
    return ivory->capturePatch() != saved ? 0 : 1964;
}

int capturePreview()
{
    const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_PEDALBOARD_PERFORMANCE_SCREENSHOT", {});
    if (!juce::File::isAbsolutePath(path)) return 0;
    Fixture test;
    const std::array pedals {Pedal::parametricEq, Pedal::ringMod, Pedal::loFi, Pedal::scaleHarmony, Pedal::split, Pedal::overdrive,
                             Pedal::chorus, Pedal::routeMix, Pedal::delay, Pedal::looper, Pedal::tremolo, Pedal::reverb};
    for (size_t i = 0; i < pedals.size(); ++i) test.place(i, pedals[i]);
    const auto layout = test.board->layout();
    test.set(test.board->controls(layout[8]).sync, 8);
    test.board->setExpression(layout[8], 0, std::pair{0.0f, 1.0f});
    test.board->selectScene(2);
    const std::unique_ptr<juce::AudioProcessorEditor> editor(test.board->createEditor());
    auto output = juce::File(path).createOutputStream();
    return output && output->setPosition(0) && output->truncate().wasOk() &&
        juce::PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds()), *output) ? 0 : 1890;
}
}

int runPedalboardPerformanceTest()
{
    for (const auto test : {testStrumTuner, testTempo, testScenes, testTrailsAndExpression, testDrives, testDriveBypassHistory,
                            testOrangeEdgeStack, testGraphicFaderPopup, testRouting, testNewPedals, testExpandedBoard,
                            testNewBoardSounds, testNoiseGateVoices, testPhotoInspiredSounds, testInspirationPedals, testCrimsonOverdrive,
                            testGoldCascadeAndRadioCut, testNewSingleEffects, testOlderPedalScenes, testToneModes, testLooperDirections, testClassicPedals, testGlassforgeDrive,
                            testRecentFactoryPatches, testSongPatchRouting, testPedalHover, testSoundMeadowLayout, captureCoveragePreview, capturePreview})
        if (const auto result = test()) return result;
    return 0;
}
