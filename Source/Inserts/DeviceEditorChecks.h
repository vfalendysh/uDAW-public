#pragma once

#include "../Shared/Ui/InstrumentPanel.h"
#include "../Shared/Ui/PluginValueButton.h"
#include <cstdio>
#include "../Daw/Tests/Window/DispatchWindowMessages.h"

namespace studio::deviceChecks
{
inline juce::Image face(juce::TextButton& button, bool over = false, bool pressed = false)
{
    juce::Image image(juce::Image::ARGB, pluginActionSize, pluginActionSize, true);
    juce::Graphics g(image);
    button.paintButton(g, over, pressed);
    return image;
}

inline int differentPixels(const juce::Image& a, const juce::Image& b)
{
    const juce::Image::BitmapData first(a, juce::Image::BitmapData::readOnly);
    const juce::Image::BitmapData second(b, juce::Image::BitmapData::readOnly);
    int count = 0;
    for (int y = 0; y < a.getHeight(); ++y)
        for (int x = 0; x < a.getWidth(); ++x)
            count += first.getPixelColour(x, y) != second.getPixelColour(x, y);
    return count;
}

inline bool paintsIcon(juce::TextButton& button, instrumentPanel::SwitchButton* key, PluginHeaderLook* header)
{
    if (key && !key->icon) return false;
    if (!key && (!header || !header->instrument)) return false;
    const auto normal = face(button);
    if (button.isEnabled())
    {
        const auto hover = face(button, true);
        if (differentPixels(normal, hover) < 30 || differentPixels(hover, face(button, true, true)) < 30)
            return false;
    }
    // Check the actual painter separately from the key cap and selection ring.
    juce::Image icon(juce::Image::ARGB, pluginActionSize, pluginActionSize, true);
    {
        juce::Graphics g(icon);
        if (key)
        {
            g.setColour(juce::Colours::white);
            g.addTransform(juce::AffineTransform::translation(18.f, 18.f));
            key->icon(g, key->choice);
        }
        else if (button.getComponentID() == "advanced-settings")
        {
            auto cap = juce::Image(juce::Image::ARGB, pluginActionSize, pluginActionSize, true);
            juce::Graphics background(cap);
            const auto colour = button.getToggleState() ? juce::TextButton::buttonOnColourId
                                                        : juce::TextButton::buttonColourId;
            header->drawButtonBackground(background, button, button.findColour(colour), false, false);
            return differentPixels(normal, cap) >= 8;
        }
        else header->drawButtonText(g, button, false, false);
    }
    const juce::Image::BitmapData pixels(icon, juce::Image::BitmapData::readOnly);
    int ink = 0;
    for (int y = 2; y < icon.getHeight() - 2; ++y)
        for (int x = 2; x < icon.getWidth() - 2; ++x)
            ink += !pixels.getPixelColour(x, y).isTransparent();
    return ink >= 8;
}

// Check real hit targets, including clipping by ancestors and overlays.
inline bool inspect(juce::Component& parent, juce::TextButton*& presets, int& count)
{
    const bool selector = dynamic_cast<instrumentPanel::Selector*>(&parent) != nullptr;
    juce::Rectangle<int> previous, previousHeader;
    for (auto* child : parent.getChildren())
    {
        if (!child->isVisible()) continue;
        if (dynamic_cast<juce::ComboBox*>(child)) return false;
        if (auto* button = dynamic_cast<juce::TextButton*>(child))
        {
            if (auto* choice = dynamic_cast<PluginValueButton*>(button))
            {
                if (choice->getText().isEmpty() || choice->getTitle().isEmpty() ||
                    choice->getTooltip().isEmpty() || !choice->getWantsKeyboardFocus() ||
                    !parent.getLocalBounds().contains(choice->getBounds())) return false;
                continue;
            }
            if (dynamic_cast<instrumentPanel::ChoiceReadout*>(button))
            {
                if (button->getWantsKeyboardFocus() || button->onClick || button->getButtonText().isEmpty()) return false;
                continue;
            }
            const auto id = button->getComponentID();
            const auto bounds = button->getBounds();
            auto* key = dynamic_cast<instrumentPanel::SwitchButton*>(button);
            auto* header = dynamic_cast<PluginHeaderLook*>(&button->getLookAndFeel());
            const bool hasIcon = paintsIcon(*button, key, header);
            auto* root = parent.getTopLevelComponent();
            const auto target = root->getLocalArea(button, button->getLocalBounds());
            const auto hit = [&](int x, int y) { return root->getComponentAt(x, y) == button; };
            const auto right = target.getRight() - 2, bottom = target.getBottom() - 2;
            const bool clear = hit(target.getCentreX(), target.getCentreY()) &&
                hit(target.getX() + 1, target.getY() + 1) && hit(right, bottom) &&
                hit(target.getX() + 1, bottom) && hit(right, target.getY() + 1);
            const auto gap = [](auto a, auto b) { return std::max(a.getX(), b.getX()) - std::min(a.getRight(), b.getRight()); };
            if (!hasIcon || !clear || bounds.getWidth() != 36 || bounds.getHeight() != 36 ||
                !parent.getLocalBounds().contains(bounds) || button->getTitle().isEmpty() ||
                button->getTooltip().isEmpty() || (button->isEnabled() && !button->getWantsKeyboardFocus()) ||
                (header && !previousHeader.isEmpty() && (gap(bounds, previousHeader) != 12 || bounds.getY() != previousHeader.getY())) ||
                (selector && !previous.isEmpty() && (bounds.getX() - previous.getRight() != 12 ||
                                                      bounds.getY() != previous.getY())))
            {
                std::fprintf(stderr, "Invalid icon %s [%s] in %s, icon=%d, hit=%d, title=%s, tip=%s, focus=%d\n",
                             id.toRawUTF8(), bounds.toString().toRawUTF8(), parent.getLocalBounds().toString().toRawUTF8(),
                             hasIcon, clear, button->getTitle().toRawUTF8(), button->getTooltip().toRawUTF8(),
                             button->getWantsKeyboardFocus());
                return false;
            }
            previous = bounds;
            if (header)
            {
                previousHeader = bounds;
                if (id != "plugin-about" && id != "advanced-settings") presets = button;
            }
            ++count;
        }
        else if (!inspect(*child, presets, count))
            return false;
    }
    return true;
}

inline bool verifyEditor(const char* path, std::unique_ptr<juce::AudioProcessor> processor =
                              std::unique_ptr<juce::AudioProcessor>(createPluginFilter()))
{
    processor->setRateAndBufferSizeDetails(48000, 512);
    processor->prepareToPlay(48000, 512);
    std::unique_ptr<juce::AudioProcessorEditor> editor(processor->createEditor());
    juce::TextButton* presets = nullptr;
    int count = 0;
    if (!editor) return false;
    editor->setVisible(true);
    if (!inspect(*editor, presets, count) || !presets || !presets->onClick) return false;

    juce::Component *cancel = nullptr, *apply = nullptr;
    for (auto* child : editor->getChildren())
    {
        if (child->getComponentID().endsWith("-cancel")) cancel = child;
        if (child->getComponentID().endsWith("-use")) apply = child;
    }
    if (!cancel || !apply || apply->getX() - cancel->getRight() != 12 || apply->getY() != cancel->getY())
        return false;

    const auto width = editor->getWidth();
    presets->onClick();
    if (!presets->getToggleState() || editor->getWidth() <= width) return false;
    int openCount = 0;
    juce::TextButton* openPresets = nullptr;
    if (!inspect(*editor, openPresets, openCount) || openPresets != presets || openCount != count) return false;
    const auto enabled = face(*presets);
    presets->setEnabled(false);
    const auto disabled = face(*presets);
    presets->setEnabled(true);
    if (differentPixels(enabled, disabled) < 30) return false;
    if (path)
    {
        const auto file = juce::File::getCurrentWorkingDirectory().getChildFile(path);
        auto stream = file.getSiblingFile(file.getFileNameWithoutExtension() + "-open.png").createOutputStream();
        if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds()), *stream))
            return false;
    }
    presets->onClick();
    if (editor->getWidth() != width || presets->getToggleState()) return false;
   #if JUCE_WINDOWS
    if (!static_cast<juce::Component&>(*presets).keyPressed(juce::KeyPress(juce::KeyPress::returnKey)) ||
        !app::dispatchWindowMessagesUntil([&] { return presets->getToggleState() && editor->getWidth() > width; }))
        return false;
    if (juce::SystemStats::getEnvironmentVariable("UDAW_TEST_EDITOR_FOCUS", {}) == "1")
    {
        // A peer is required for JUCE to grant actual keyboard focus.
        editor->setTopLeftPosition(-10000, -10000);
        editor->addToDesktop(juce::ComponentPeer::windowIsTemporary);
        cancel->grabKeyboardFocus();
        const auto selected = face(*presets);
        presets->grabKeyboardFocus();
        if (!presets->hasKeyboardFocus(false) || differentPixels(selected, face(*presets)) < 30)
            return false;
        editor->removeFromDesktop();
    }
    presets->onClick();
    if (editor->getWidth() != width || presets->getToggleState()) return false;
   #endif
    editor.reset();
    processor->releaseResources();
    std::printf("%s: %d icon buttons, 36x36, 12px gaps, keyboard and preset drawer OK\n",
                processor->getName().toRawUTF8(), count);
    return true;
}
}
