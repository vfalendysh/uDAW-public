#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <initializer_list>
#include <vector>

namespace studio
{
inline constexpr std::array legacyLanguageCodes {"en", "fr", "es", "de", "it", "uk"};

struct UiLanguagePack { juce::String code, name; };
std::vector<UiLanguagePack> availableUiLanguages();
void setUiLanguage(const juce::String& code);
juce::String tr(const juce::String& english);
juce::String trf(const juce::String& english, std::initializer_list<juce::String> values);
juce::String menuCaption(const juce::String& english);
juce::String nativeMenuText(const juce::String& english, juce::String* usedMnemonics = nullptr);
void setUiCaption(juce::Button&, const juce::String& english);
void setUiCaption(juce::Label&, const juce::String& english);
void useUiCaptionTitleCase(juce::Label&);
void setUiTitle(juce::Component&, const juce::String& english);
void setUiTooltip(juce::Component&, const juce::String& english);
void refreshUiTranslations(juce::Component&);
bool testUiLanguages();

class UiMenu : public juce::PopupMenu
{
public:
    using PopupMenu::addItem;
    using PopupMenu::addSubMenu;
    void addItem(int id, const char* english, bool enabled = true, bool ticked = false)
    {
        PopupMenu::addItem(id, menuCaption(english), enabled, ticked);
    }

    void addSubMenu(const char* english, juce::PopupMenu subMenu, bool enabled = true,
                    std::unique_ptr<juce::Drawable> image = {}, bool ticked = false, int id = 0)
    {
        PopupMenu::addSubMenu(menuCaption(english), std::move(subMenu), enabled, std::move(image), ticked, id);
    }
};
}
