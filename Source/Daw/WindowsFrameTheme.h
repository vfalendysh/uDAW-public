#pragma once

// Paints the main window's native title bar, menu bar and drop-down menus in the
// active colour scheme while keeping the Win32 menu for keyboard and screen-reader use.

#if JUCE_WINDOWS
#include "../Shared/Ui/ControlStyle.h"
#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <vssym32.h>

namespace studio::windowsFrame
{
// Windows sends these undocumented messages to themed windows before it paints the
// menu bar. Handling them is the established way to colour a classic menu bar.
inline constexpr UINT drawMenuMessage = 0x0091, drawMenuItemMessage = 0x0092;

struct DrawMenu
{
    HMENU menu;
    HDC dc;
    DWORD flags;
};

union MenuItemMetrics
{
    struct { DWORD cx, cy; } bar[2];
    struct { DWORD cx, cy; } popup[4];
};

struct MenuPopupMetrics
{
    DWORD widths[4];
    DWORD updateMaxWidths : 2;
};

struct DrawMenuItem
{
    DRAWITEMSTRUCT item;
    DrawMenu menu;
    struct { int position; MenuItemMetrics metrics; MenuPopupMetrics popup; } entry;
};

inline COLORREF toColorRef(juce::Colour colour) { return RGB(colour.getRed(), colour.getGreen(), colour.getBlue()); }

inline DWORD windowsBuild()
{
    static const auto build = [] {
        using GetVersion = LONG (WINAPI*)(OSVERSIONINFOW*);
        OSVERSIONINFOW info {sizeof(info)};
        if (const auto ntdll = GetModuleHandleW(L"ntdll.dll"))
            if (const auto get = reinterpret_cast<GetVersion>(GetProcAddress(ntdll, "RtlGetVersion")); get && get(&info) == 0)
                return info.dwBuildNumber;
        return DWORD {};
    }();
    return build;
}

// Windows high-contrast themes take priority over uDAW's colour schemes.
inline bool systemHighContrast()
{
    HIGHCONTRASTW contrast {sizeof(contrast)};
    return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) && (contrast.dwFlags & HCF_HIGHCONTRASTON);
}

inline bool customised() { return !systemHighContrast(); }

struct MenuColours
{
    juce::Colour bar, hot, open, text, inactiveText;
};

inline MenuColours menuColours(const InterfaceColours& colours)
{
    return {colours.background, colours.panel, colours.active, colours.foreground, colours.secondary};
}

// Drop-down menus use the Windows dark or light menu style that matches the scheme.
inline void setMenuMode(bool dark)
{
    if (windowsBuild() < 18362) return;
    static const auto uxtheme = LoadLibraryExW(L"uxtheme.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (uxtheme == nullptr) return;
    using SetPreferredAppMode = int (WINAPI*)(int);
    using FlushMenuThemes = void (WINAPI*)();
    static const auto setMode = reinterpret_cast<SetPreferredAppMode>(GetProcAddress(uxtheme, MAKEINTRESOURCEA(135)));
    static const auto flush = reinterpret_cast<FlushMenuThemes>(GetProcAddress(uxtheme, MAKEINTRESOURCEA(136)));
    constexpr int forceDark = 2, forceLight = 3;
    if (setMode) setMode(dark ? forceDark : forceLight);
    if (flush) flush();
}

inline void applyCaption(HWND window, const InterfaceColours& colours)
{
    constexpr DWORD darkModeAttribute = 20, captionColourAttribute = 35, textColourAttribute = 36;
    constexpr COLORREF systemDefault = 0xFFFFFFFF;
    const auto useCustom = customised();
    const BOOL dark = useCustom && !colours.light;
    if (windowsBuild() >= 18985)
        DwmSetWindowAttribute(window, darkModeAttribute, &dark, sizeof(dark));
    // Windows 11 accepts exact caption colours. Earlier versions ignore these attributes.
    const auto caption = useCustom ? toColorRef(colours.background) : systemDefault;
    const auto text = useCustom ? toColorRef(colours.foreground) : systemDefault;
    DwmSetWindowAttribute(window, captionColourAttribute, &caption, sizeof(caption));
    DwmSetWindowAttribute(window, textColourAttribute, &text, sizeof(text));
    setMenuMode(useCustom && !colours.light);
}

inline void fill(HDC dc, const RECT& area, juce::Colour colour)
{
    if (const auto brush = CreateSolidBrush(toColorRef(colour)))
    {
        FillRect(dc, &area, brush);
        DeleteObject(brush);
    }
}

inline RECT menuBarInWindow(HWND window, bool& found)
{
    MENUBARINFO info {sizeof(info)};
    RECT frame {};
    found = GetMenuBarInfo(window, OBJID_MENU, 0, &info) && GetWindowRect(window, &frame);
    if (!found) return {};
    auto bar = info.rcBar;
    OffsetRect(&bar, -frame.left, -frame.top);
    return bar;
}

class MenuBarPainter
{
public:
    ~MenuBarPainter() { closeTheme(); }

    void closeTheme()
    {
        if (theme != nullptr) CloseThemeData(theme);
        theme = nullptr;
    }

    // Returns true when the message was painted here.
    bool handle(HWND window, UINT message, LPARAM lParam, const InterfaceColours& colours)
    {
        if (!customised()) return false;
        const auto palette = menuColours(colours);
        if (message == drawMenuMessage)
        {
            bool found = false;
            auto bar = menuBarInWindow(window, found);
            if (!found) return false;
            // Cover the row above the bar that the default painter leaves in the system colour.
            bar.top -= 1;
            fill(reinterpret_cast<DrawMenu*>(lParam)->dc, bar, palette.bar);
            return true;
        }
        if (message == drawMenuItemMessage)
        {
            auto& draw = *reinterpret_cast<DrawMenuItem*>(lParam);
            wchar_t caption[256] {};
            MENUITEMINFOW item {sizeof(item), MIIM_STRING};
            item.dwTypeData = caption;
            item.cch = static_cast<UINT>(std::size(caption) - 1);
            if (!GetMenuItemInfoW(draw.menu.menu, static_cast<UINT>(draw.entry.position), TRUE, &item)) return false;

            const auto state = draw.item.itemState;
            const auto open = (state & ODS_SELECTED) != 0;
            const auto hot = (state & ODS_HOTLIGHT) != 0;
            const auto dimmed = (state & (ODS_INACTIVE | ODS_GRAYED | ODS_DISABLED)) != 0;
            fill(draw.menu.dc, draw.item.rcItem, open ? palette.open : hot ? palette.hot : palette.bar);

            if (theme == nullptr) theme = OpenThemeData(window, L"Menu");
            DWORD format = DT_CENTER | DT_SINGLELINE | DT_VCENTER;
            if (state & ODS_NOACCEL) format |= DT_HIDEPREFIX;
            DTTOPTS options {sizeof(options), DTT_TEXTCOLOR};
            options.crText = toColorRef(dimmed && !open && !hot ? palette.inactiveText : palette.text);
            auto area = draw.item.rcItem;
            if (theme != nullptr)
                DrawThemeTextEx(theme, draw.menu.dc, MENU_BARITEM, MBI_NORMAL, caption, static_cast<int>(item.cch),
                                format, &area, &options);
            else
            {
                SetBkMode(draw.menu.dc, TRANSPARENT);
                SetTextColor(draw.menu.dc, options.crText);
                DrawTextW(draw.menu.dc, caption, static_cast<int>(item.cch), &area, format);
            }
            return true;
        }
        return false;
    }

    // The default frame painter draws a light line between the menu bar and the client area.
    static void coverMenuBarEdge(HWND window, const InterfaceColours& colours)
    {
        if (!customised() || GetMenu(window) == nullptr) return;
        RECT client {}, frame {};
        if (!GetClientRect(window, &client) || !GetWindowRect(window, &frame)) return;
        MapWindowPoints(window, nullptr, reinterpret_cast<POINT*>(&client), 2);
        OffsetRect(&client, -frame.left, -frame.top);
        RECT edge {client.left, client.top - 1, client.right, client.top};
        if (const auto dc = GetWindowDC(window))
        {
            fill(dc, edge, menuColours(colours).bar);
            ReleaseDC(window, dc);
        }
    }

private:
    HTHEME theme = nullptr;
};
}
#endif
