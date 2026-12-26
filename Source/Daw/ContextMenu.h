#pragma once

#include "DawMenu.h"

namespace studio
{
// Extensions contribute to a section without knowing which other sections
// are present. Compose only once, after all optional actions are known.
template <typename Menu>
class MenuSections
{
public:
    MenuSections() = default;
    explicit MenuSections(const shortcuts::Profile& bindings)
        : sections{Menu(bindings), Menu(bindings), Menu(bindings),
                   Menu(bindings), Menu(bindings), Menu(bindings)} {}

    Menu& primary()     { return sections[0]; }
    Menu& clipboard()   { return sections[1]; }
    Menu& tools()       { return sections[2]; }
    Menu& properties()  { return sections[3]; }
    Menu& visibility()  { return sections[4]; }
    Menu& destructive() { return sections[5]; }

    Menu build() const
    {
        Menu menu;
        bool populated = false;
        for (const auto& section : sections)
        {
            bool separate = populated;
            juce::PopupMenu::MenuItemIterator items(section);
            while (items.next())
            {
                const auto& item = items.getItem();
                if (item.isSeparator)
                {
                    separate = populated;
                    continue;
                }
                if (separate) menu.addSeparator();
                static_cast<juce::PopupMenu&>(menu).addItem(item);
                populated = true;
                separate = false;
            }
        }
        return menu;
    }

private:
    std::array<Menu, 6> sections;
};

using ContextMenu = MenuSections<DawMenu>;
using LocalMenu = MenuSections<UiMenu>;
}
