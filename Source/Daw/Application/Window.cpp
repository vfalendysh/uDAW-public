#include "Window.h"
#include "AppHelpers.h"
#include "../DawMenu.h"
#include "../DawMenuLayout.h"
#include "../Editor/Editor.h"
#include "../InsertActions.h"
#include "../ProjectFiles.h"
#include "../ProjectLoadingView.h"
#include "../../Shared/Ui/UiLanguage.h"
#include <algorithm>

#if JUCE_WINDOWS
 #include <commctrl.h>
#endif

namespace studio::app
{
Window::Window(const juce::File& preferencesFile, bool skipStartupPlugins,
               std::unique_ptr<ProjectLoadingView> splash, bool initialSetup,
               bool discoverBundledPlugins, bool openHub)
    : DocumentWindow(windowTitle("Untitled project"), background, allButtons, false), windowPreferences(preferencesFile),
      startupScreen(std::move(splash))
{
    const auto placement = windowPreferences.read();
    setUiLanguage(placement.settings.language);
    setName(windowTitle(tr("Untitled project")));
    setUsingNativeTitleBar(true);
    setResizable(true, false);
    setResizeLimits(955, 560, 3840, 2160);
    centreWithSize(1220, 740);
    // Set the final window styles before creating the peer. Changing these on
    // a desktop window recreates it and briefly brings the old startup frame forward.
    #if JUCE_WINDOWS
    const bool maximised = placement.windowPlacement.startsWithIgnoreCase("fs ");
    const auto bounds = maximised ? placement.windowPlacement.substring(3) : placement.windowPlacement;
    const bool restored = restoreWindowStateFromString(bounds);
    addToDesktop();
    handle = static_cast<HWND>(getPeer()->getNativeHandle());
    // Cache the normal rectangle for a later unmaximize or restart.
    restoreWindowStateFromString(getBounds().toString());
    if (placement.fullScreen)
    {
        const auto normalBounds = getBounds().toString();
        toggleFullScreen();
        if (fullScreen)
        {
            normalWindowPlacement = (maximised && restored ? "fs " : "") + normalBounds;
            windowPlacement.showCmd = maximised && restored ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL;
        }
    }
    #else
    addToDesktop();
    if (placement.windowPlacement.isNotEmpty())
        restoreWindowStateFromString(placement.windowPlacement);
    #endif
    setContentOwned(new Editor(preferencesFile, discoverBundledPlugins && !skipStartupPlugins), false);
    editor().onToggleFullScreen = [this] { toggleFullScreen(); };
    #if JUCE_WINDOWS
    editor().onMenuChanged = [this] { installWindowsMenu(); };
    installWindowsMenu();
    #endif
    #if JUCE_WINDOWS
    auto reveal = [this, maximised, restored, openHub] {
        // The Windows renderer paints on first show. Reveal the frame after the
        // editor, restored workspace and native menu are ready.
        ShowWindow(handle, maximised && restored && !fullScreen ? SW_SHOWMAXIMIZED : SW_SHOW);
        setVisible(true);
        startupScreen.reset();
        if (auto* dialog = juce::Component::getCurrentlyModalComponent())
            dialog->toFront(true);
        else
        {
            SetForegroundWindow(handle);
            if (GetForegroundWindow() == handle) editor().grabKeyboardFocus();
        }
        editor().offerStartupRecovery(openHub);
    };
    #else
    auto reveal = [this, fullScreen = placement.fullScreen, openHub] {
        if (fullScreen)
            toggleFullScreen();
        setVisible(true);
        startupScreen.reset();
        juce::MessageManager::callAsync([safe = juce::Component::SafePointer<Window>(this)] {
            if (auto* window = safe.getComponent())
            {
                auto* dialog = juce::Component::getCurrentlyModalComponent();
                (dialog ? dialog : window)->toFront(true);
                if (!dialog) window->editor().grabKeyboardFocus();
            }
        });
        editor().offerStartupRecovery(openHub);
    };
    #endif
    auto finishStartup = [safe = juce::Component::SafePointer<Window>(this), reveal = std::move(reveal), initialSetup] {
        if (!safe) return;
        if (initialSetup)
        {
            safe->startupScreen.reset();
            safe->editor().showFirstRunSetup([safe, reveal] { if (safe) reveal(); });
        }
        else reveal();
    };
    editor().restoreLastProject(skipStartupPlugins, startupScreen.get(), [this, finishStartup = std::move(finishStartup)] {
        const auto remaining = startupScreen ? startupScreen->remainingDisplayTime() : 0;
        if (remaining == 0)
            finishStartup();
        else
            juce::Timer::callAfterDelay(remaining, finishStartup);
    });
}

Window::~Window()
{
    HostedPluginWindow::disposeOwned(*this);
    #if JUCE_WINDOWS
    windowPreferences.saveWindowPlacement(fullScreen ? normalWindowPlacement : getWindowStateAsString(), fullScreen);
    if (handle != nullptr)
    {
        RemoveWindowSubclass(handle, menuProc, 1);
        SetMenu(handle, nullptr);
    }
    if (menu != nullptr)
        DestroyMenu(menu);
    for (const auto& [key, bitmap] : menuBitmaps)
        DeleteObject(bitmap);
    #else
    windowPreferences.saveWindowPlacement(getWindowStateAsString(), false);
    #endif
}

void Window::closeButtonPressed() { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
void Window::requestQuit() { editor().requestQuit(); }

Editor& Window::editor() const { return *static_cast<Editor*>(getContentComponent()); }

void Window::toggleFullScreen()
{
    #if JUCE_WINDOWS
    if (handle == nullptr)
        return;
    constexpr UINT frameChange = SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_NOSENDCHANGING;
    if (fullScreen)
    {
        fullScreen = false;
        SetWindowLongPtrW(handle, GWL_STYLE, windowStyle & ~static_cast<LONG_PTR>(WS_MAXIMIZE));
        SetMenu(handle, menu);
        SetWindowPlacement(handle, &windowPlacement);
        SetWindowPos(handle, nullptr, 0, 0, 0, 0, frameChange | SWP_NOSIZE | SWP_NOMOVE);
        DrawMenuBar(handle);
        return;
    }

    MONITORINFO monitor {};
    monitor.cbSize = sizeof(monitor);
    windowPlacement.length = sizeof(windowPlacement);
    if (!GetMonitorInfoW(MonitorFromWindow(handle, MONITOR_DEFAULTTONEAREST), &monitor) ||
        !GetWindowPlacement(handle, &windowPlacement))
        return;
    windowStyle = GetWindowLongPtrW(handle, GWL_STYLE);
    normalWindowPlacement = getWindowStateAsString();
    if (IsZoomed(handle))
        ShowWindow(handle, SW_RESTORE);
    fullScreen = true;
    SetMenu(handle, nullptr);
    SetWindowLongPtrW(handle, GWL_STYLE,
        (windowStyle & ~static_cast<LONG_PTR>(WS_OVERLAPPEDWINDOW | WS_MAXIMIZE)) | WS_POPUP);
    const auto& bounds = monitor.rcMonitor;
    SetWindowPos(handle, nullptr, bounds.left, bounds.top, bounds.right - bounds.left, bounds.bottom - bounds.top, frameChange);
    #else
    setFullScreen(!isFullScreen());
    #endif
}

#if JUCE_WINDOWS
HBITMAP Window::menuBitmap(const char* glyph)
{
    const auto size = std::max(12, juce::roundToInt(16 * getDesktopScaleFactor()));
    // Dark drop-down menus need light glyphs. Light and high-contrast menus use the system text colour.
    const auto system = GetSysColor(COLOR_MENUTEXT);
    const auto glyphColour = windowsFrame::customised() && !isLightScheme()
        ? text : juce::Colour(GetRValue(system), GetGValue(system), GetBValue(system));
    const auto key = std::tuple{juce::String(glyph), size, glyphColour.getARGB()};
    if (const auto found = menuBitmaps.find(key); found != menuBitmaps.end()) return found->second;

    juce::Image image(juce::Image::ARGB, size, size, true);
    {
        juce::Graphics g(image);
        g.setColour(glyphColour);
        g.addTransform(juce::AffineTransform::scale(size / 16.0f));
        g.strokePath(juce::Drawable::parseSVGPath(glyph),
                     juce::PathStrokeType(1.25f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    BITMAPINFO info {};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = size;
    info.bmiHeader.biHeight = -size;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* pixels = nullptr;
    auto bitmap = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
    if (bitmap == nullptr) return nullptr;
    auto* target = static_cast<uint32_t*>(pixels);
    for (int y = 0; y < size; ++y)
    {
        for (int x = 0; x < size; ++x)
        {
            const auto colour = image.getPixelAt(x, y);
            const auto alpha = static_cast<uint32_t>(colour.getAlpha());
            // Win32 menu bitmaps use premultiplied ARGB.
            target[y * size + x] = (alpha << 24) | ((colour.getRed() * alpha / 255) << 16) |
                                   ((colour.getGreen() * alpha / 255) << 8) | (colour.getBlue() * alpha / 255);
        }
    }
    menuBitmaps.emplace(key, bitmap);
    return bitmap;
}

void Window::setMenuIcon(HMENU popup, UINT position, const char* glyph)
{
    if (!glyph) return;
    MENUITEMINFOW item {sizeof(MENUITEMINFOW), MIIM_BITMAP};
    item.hbmpItem = menuBitmap(glyph);
    if (item.hbmpItem != nullptr) SetMenuItemInfoW(popup, position, TRUE, &item);
}

void Window::appendMenuCommands(HMENU popup, std::initializer_list<std::pair<int, const wchar_t*>> commands, juce::String& usedKeys)
{
    for (const auto& [id, title] : commands)
    {
        if (id == 0)
        {
            AppendMenuW(popup, MF_SEPARATOR, 0, nullptr);
            continue;
        }
        auto label = nativeMenuText(title, &usedKeys);
        const auto hint = shortcuts::menuHint(editor().keyBindings(), id);
        if (hint.isNotEmpty()) label += "\t" + hint;
        if (AppendMenuW(popup, MF_STRING, static_cast<UINT_PTR>(id), label.toWideCharPointer()))
        {
            setMenuIcon(popup, static_cast<UINT>(GetMenuItemCount(popup) - 1), dawMenuGlyph(id));
            menuCaptions.insert_or_assign(id, std::move(label));
        }
    }
}

void Window::installWindowsMenu()
{
    if (getPeer() == nullptr)
        return;
    handle = static_cast<HWND>(getPeer()->getNativeHandle());
    if (handle == nullptr)
        return;
    if (menu != nullptr)
    {
        SetMenu(handle, nullptr);
        DestroyMenu(menu);
    }
    menu = CreateMenu();
    menuCaptions.clear();
    viewMenu = nullptr;
    viewSubmenus.clear();
    // Commands and submenu captions compete for the same keys, even across separate appends.
    std::map<HMENU, juce::String> usedKeys;
    const auto append = [this, &usedKeys](HMENU popup, DawMenuEntries commands) {
        appendMenuCommands(popup, commands, usedKeys[popup]);
    };
    const auto add = [this, &usedKeys, &append](const wchar_t* title, std::initializer_list<std::pair<int, const wchar_t*>> commands,
                           HMENU parent = nullptr) {
        const auto popup = CreatePopupMenu();
        append(popup, commands);
        const auto owner = parent != nullptr ? parent : menu;
        const auto caption = nativeMenuText(title, &usedKeys[owner]);
        if (!parent && juce::String(title) == "&View") viewMenu = popup;
        if (popup == viewMenu || viewSubmenus.contains(parent)) viewSubmenus.insert(popup);
        if (AppendMenuW(owner, MF_POPUP, reinterpret_cast<UINT_PTR>(popup), caption.toWideCharPointer()) && parent)
            setMenuIcon(owner, static_cast<UINT>(GetMenuItemCount(owner) - 1), dawMenuGroupGlyph(title));
        return popup;
    };
    buildDawMenu(add, append,
        [&](HMENU fileMenu) {
            recentMenu = add(L"Open &recent", {}, fileMenu);
            populateRecentMenu();
        });
    SetWindowSubclass(handle, menuProc, 1, reinterpret_cast<DWORD_PTR>(this));
    windowsFrame::applyCaption(handle, interfaceColours);
    menuBarPainter.closeTheme();
    if (!fullScreen) SetMenu(handle, menu);
    DrawMenuBar(handle);
    RedrawWindow(handle, nullptr, nullptr, RDW_FRAME | RDW_INVALIDATE | RDW_UPDATENOW);
}

void Window::populateRecentMenu()
{
    while (GetMenuItemCount(recentMenu) > 0)
        DeleteMenu(recentMenu, 0, MF_BYPOSITION);

    recentMenuPaths = editor().recentProjects();
    if (recentMenuPaths.empty())
        AppendMenuW(recentMenu, MF_STRING | MF_GRAYED, 0, tr("No recent projects").toWideCharPointer());

    const auto canOpen = editor().enabledCommand(fileOpen);
    for (size_t index = 0; index < recentMenuPaths.size(); ++index)
    {
        const auto& file = recentMenuPaths[index];
        const auto exists = file.existsAsFile();
        const auto path = file.getFullPathName();
        const auto shortened = path.length() > 88 ? "..." + path.getLastCharacters(85) : path;
        const auto name = projectFiles::displayName(file);
        const auto missing = exists ? juce::String{} : " (" + tr("Missing") + ")";
        const auto label = (name.substring(0, 50) + "  -  " + shortened + missing)
                               .replace("&", "&&");
        if (AppendMenuW(recentMenu, MF_STRING | (canOpen && exists ? MF_ENABLED : MF_GRAYED),
                        recentCommandBase + index, label.toWideCharPointer()))
            setMenuIcon(recentMenu, static_cast<UINT>(GetMenuItemCount(recentMenu) - 1), dawMenuGlyph(fileOpen));
    }
    juce::String usedKeys;
    appendMenuCommands(recentMenu, {{0, nullptr}, {fileProjectBrowser, L"Project browser..."}, {fileRecover, L"Recover autosave..."}}, usedKeys);
}

LRESULT CALLBACK Window::menuProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
                                 UINT_PTR subclass, DWORD_PTR reference)
{
    auto& self = *reinterpret_cast<Window*>(reference);
    // JUCE context menus run modally, while the application's menu bar belongs
    // to Windows. End only the popups before the native loop handles this click.
    if ((message == WM_NCLBUTTONDOWN && wParam == HTMENU) ||
        (message == WM_ENTERMENULOOP && wParam == FALSE))
        juce::PopupMenu::dismissAllActiveMenus();

    if (message == windowsFrame::drawMenuMessage || message == windowsFrame::drawMenuItemMessage)
    {
        if (self.menuBarPainter.handle(window, message, lParam, interfaceColours))
            return TRUE;
    }
    else if (message == WM_NCPAINT || message == WM_NCACTIVATE)
    {
        const auto result = DefSubclassProc(window, message, wParam, lParam);
        windowsFrame::MenuBarPainter::coverMenuBarEdge(window, interfaceColours);
        return result;
    }
    else if (message == WM_THEMECHANGED || (message == WM_SETTINGCHANGE && wParam == SPI_SETHIGHCONTRAST))
    {
        self.menuBarPainter.closeTheme();
        windowsFrame::applyCaption(window, interfaceColours);
        // The rebuilt menu picks glyph bitmaps for the new colours. The old ones stay cached until exit.
        juce::MessageManager::callAsync([safe = juce::Component::SafePointer<Window>(&self)] {
            if (safe) safe->installWindowsMenu();
        });
    }
    else if (message == WM_INITMENUPOPUP)
    {
        const auto popup = reinterpret_cast<HMENU>(wParam);
        if (popup == self.recentMenu)
            self.populateRecentMenu();
        for (int i = 0; i < GetMenuItemCount(popup); ++i)
        {
            const auto command = GetMenuItemID(popup, i);
            if (command >= fileOpen && command < menuCommandEnd)
            {
                const auto id = static_cast<int>(command);
                EnableMenuItem(popup, command, MF_BYCOMMAND | (self.editor().enabledCommand(id) ? MF_ENABLED : MF_GRAYED));
                const auto checked = id == viewFullScreen ? self.fullScreen : self.editor().checkedCommand(id);
                if (id == trackSettings || id == trackToggleRoll || id == trackPin)
                {
                    // Reuse the original caption (including translated access keys and any remapped hint)
                    // as soon as the selection changes back.
                    if (const auto original = self.menuCaptions.find(id); original != self.menuCaptions.end())
                    {
                        auto label = original->second;
                        const auto hint = label.fromFirstOccurrenceOf("\t", true, false);
                        if (id == trackSettings && self.editor().isHeaderSelected(-1))
                            label = nativeMenuText("Master &settings...") + hint;
                        else if (id == trackToggleRoll && checked)
                            label = nativeMenuText("Close piano roll") + hint;
                        else if (id == trackPin && checked)
                            label = nativeMenuText("Unpin tracks") + hint;
                        MENUITEMINFOW item {sizeof(MENUITEMINFOW), MIIM_STRING};
                        item.dwTypeData = const_cast<LPWSTR>(label.toWideCharPointer());
                        SetMenuItemInfoW(popup, command, FALSE, &item);
                    }
                }
                if (self.viewSubmenus.contains(popup))
                {
                    const auto caption = self.menuCaptions.find(id);
                    if (caption == self.menuCaptions.end()) continue;
                    auto label = caption->second;
                    if (checked)
                        label += (label.containsChar('\t') ? "  " : "\t") + juce::String::charToString(0x2713);
                    MENUITEMINFOW item {sizeof(MENUITEMINFOW), MIIM_STRING};
                    item.dwTypeData = const_cast<LPWSTR>(label.toWideCharPointer());
                    SetMenuItemInfoW(popup, command, FALSE, &item);
                }
                else
                    CheckMenuItem(popup, command, MF_BYCOMMAND | (checked ? MF_CHECKED : MF_UNCHECKED));
            }
        }
    }
    // JUCE counts VK_APPS as a modifier and never sends keyPressed for it.
    else if (message == WM_KEYDOWN && wParam == VK_APPS && (lParam & (1L << 30)) == 0 &&
             (juce::ModifierKeys::getCurrentModifiersRealtime().getRawFlags() & shortcuts::modifierMask) == 0 &&
             self.editor().showKeyboardMenu())
    {
        return 0;
    }
    else if (message == WM_KEYDOWN && wParam == VK_F11 &&
             self.editor().keyBindings().match({juce::KeyPress::F11Key,
                 juce::ModifierKeys::getCurrentModifiersRealtime().getRawFlags() & shortcuts::modifierMask}) ==
             shortcuts::find(viewFullScreen))
    {
        if ((lParam & (1L << 30)) == 0 && !self.isCurrentlyBlockedByAnotherModalComponent())
            self.toggleFullScreen();
        return 0;
    }
    else if (message == WM_COMMAND && lParam == 0 && HIWORD(wParam) == 0)
    {
        const auto command = static_cast<int>(LOWORD(wParam));
        if (command >= fileOpen && command < menuCommandEnd)
        {
            if (self.editor().enabledCommand(command))
                self.editor().runCommand(command);
            return 0;
        }
        const auto recentIndex = command - recentCommandBase;
        if (juce::isPositiveAndBelow(recentIndex, static_cast<int>(self.recentMenuPaths.size())))
        {
            self.editor().requestOpenProject(self.recentMenuPaths[static_cast<size_t>(recentIndex)]);
            return 0;
        }
    }
    else if (message == WM_NCDESTROY)
    {
        RemoveWindowSubclass(window, menuProc, subclass);
        self.handle = nullptr;
    }
    return DefSubclassProc(window, message, wParam, lParam);
}
#endif
}
