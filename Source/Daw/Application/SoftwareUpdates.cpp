#include "SoftwareUpdates.h"
#include "../../Shared/Ui/SettingsPanel.h"
#if JUCE_WINDOWS && defined(UDAW_ENABLE_TESTS)
 #include "../Tests/Window/DialogAudit.h"
#endif

#if JUCE_WINDOWS
 #include <windows.h>

namespace studio::app
{
namespace
{
constexpr auto stableChannel = 1;

struct UpdateSettings
{
    bool checkAtStartup = false;
    int channel = stableChannel;

    bool operator==(const UpdateSettings&) const = default;
};

juce::File localUpdateRoot()
{
    const auto path = juce::SystemStats::getEnvironmentVariable("LOCALAPPDATA", {});
    return juce::File::isAbsolutePath(path) ? juce::File(path).getChildFile("uDAW") : juce::File{};
}

juce::File updatePreferences()
{
    const auto root = localUpdateRoot();
    return root == juce::File{} ? juce::File{} : root.getChildFile("Updates/preferences.txt");
}

UpdateSettings readUpdateSettings(const juce::File& file)
{
    juce::StringArray lines;
    file.readLines(lines);
    const auto mode = lines[0].trim();
    return {mode == "automatic" || mode == "notify", lines[1].trim() == "beta" ? 2 : stableChannel};
}

bool saveUpdateSettings(const juce::File& file, UpdateSettings settings, bool migrate = false)
{
    if (!migrate && readUpdateSettings(file) == settings)
        return true;

    if (file == juce::File{} || file.getParentDirectory().createDirectory().failed())
        return false;

    const auto contents = juce::String(settings.checkAtStartup ? "notify" : "manual") + "\n" + (settings.channel == 2 ? "beta\n" : "stable\n");
    juce::TemporaryFile temporary(file);
    return temporary.getFile().replaceWithText(contents, false, false, "\n") &&
           temporary.overwriteTargetFileWithTemporary();
}

bool saveStartupSetting(const juce::File& file, bool enabled)
{
    auto settings = readUpdateSettings(file);
    if (enabled == settings.checkAtStartup)
        return true;

    settings.checkAtStartup = enabled;
    return saveUpdateSettings(file, settings);
}

void migrateLegacyAutomaticMode(const juce::File& file)
{
    juce::StringArray lines;
    file.readLines(lines);
    if (lines[0].trim() == "automatic")
        saveUpdateSettings(file, {true, lines[1].trim() == "beta" ? 2 : stableChannel}, true);
}

enum class UpdateLaunch { started, missing, failed };

UpdateLaunch launchVersionCheck(bool startupCheck, const juce::String& language)
{
    const auto helper = juce::File::getSpecialLocation(juce::File::currentExecutableFile).getSiblingFile("uDAWUpdate.exe");
    if (!helper.existsAsFile())
        return UpdateLaunch::missing;

    juce::ChildProcess process;
    // Earlier helpers only accept --check and --background, which could install a release.
    const auto* argument = startupCheck ? " --startup-version-check " : " --version-check ";
    const auto args = helper.getFullPathName().quoted() + argument + juce::String(static_cast<juce::int64>(GetCurrentProcessId()));
    const auto valid = language.isNotEmpty() && language.length() <= 32 &&
        language.containsOnly("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_");
    return process.start(valid ? args + " " + language : args, 0) ? UpdateLaunch::started : UpdateLaunch::failed;
}

class SoftwareUpdatesView final : public juce::Component
{
public:
    SoftwareUpdatesView(UpdateSettings settings, juce::File file, juce::String language = "en")
        : preferencesFile(std::move(file)), initialSettings(settings), noticeLanguage(std::move(language))
    {
        SettingsPanel::styleLabel(channelLabel, "Update channel");
        SettingsPanel::styleChoice(channel, "Update channel");
        setUiCaption(startup, "Check for updates when app starts");
        startup.setToggleState(settings.checkAtStartup, juce::dontSendNotification);
        startup.setWantsKeyboardFocus(true);
        startup.setColour(juce::ToggleButton::tickDisabledColourId, text);
        channel.setColour(juce::ComboBox::arrowColourId, text);
        startup.setColour(juce::ToggleButton::textColourId, text);
        startup.setColour(juce::ToggleButton::tickColourId, accent);
        channel.addItem(tr("Stable"), stableChannel);
        channel.addItem(tr("Beta"), 2);
        channel.setSelectedId(settings.channel, juce::dontSendNotification);

        SettingsPanel::styleLabel(notice, "Version checks only. Download and install releases manually.");
        notice.setBorderSize({});

        addAndMakeVisible(settingsPanel);
        for (juce::Component* child : std::array<juce::Component*, 4>{&startup, &channelLabel, &channel, &notice})
            settingsPanel.addAndMakeVisible(*child);
        for (auto* button : {&check, &cancel, &apply})
            addAndMakeVisible(*button);

        check.onClick = [this] { if (save()) launch(); };
        apply.onClick = [this] { if (save()) close(); };
        cancel.onClick = [this] { close(); };
        setSize(544, SettingsPanel::heightForRows(3) + 3 * SettingsPanel::padding + settingsFooterHeight);
    }

#if defined(UDAW_ENABLE_TESTS)
    bool testStartupActions()
    {
        if (startup.getToggleState() || channel.getNumItems() != 2 || preferencesFile.existsAsFile())
            return false;
        apply.onClick();
        if (preferencesFile.existsAsFile())
            return false;

        startup.setToggleState(true, juce::dontSendNotification);
        channel.setSelectedId(2, juce::dontSendNotification);
        cancel.onClick();
        if (preferencesFile.existsAsFile())
            return false;
        apply.onClick();
        return readUpdateSettings(preferencesFile) == UpdateSettings{true, 2};
    }

    bool hasStandardLayout() const
    {
        using Grid = SettingsPanel;
        const auto rows = settingsPanel.contentBounds();
        return settingsPanel.getX() == Grid::padding &&
               getWidth() - settingsPanel.getRight() == Grid::padding &&
               settingsPanel.getY() == Grid::padding &&
               rows.getY() == SettingsPanel::titleHeight + Grid::padding &&
               startup.getBounds() == rows.withHeight(Grid::rowHeight) &&
               channel.getY() - startup.getBottom() == Grid::padding &&
               channel.getX() - channelLabel.getRight() == Grid::padding &&
               channelLabel.getWidth() == Grid::labelWidth &&
               channel.getHeight() == Grid::rowHeight &&
               notice.getY() - channel.getBottom() == Grid::padding &&
               settingsPanel.getHeight() - notice.getBottom() == Grid::padding &&
               cancel.getY() - settingsPanel.getBottom() == Grid::padding &&
               getHeight() - cancel.getBottom() == Grid::padding &&
               apply.getRight() == settingsPanel.getRight() &&
               apply.getX() - cancel.getRight() == Grid::padding &&
               check.getX() == settingsPanel.getX() && check.getY() == apply.getY();
    }
#endif

    void paint(juce::Graphics& graphics) override { graphics.fillAll(panel); }

    void resized() override
    {
        using Grid = SettingsPanel;
        auto area = getLocalBounds().reduced(Grid::padding);
        auto footer = layoutSettingsFooter(area.removeFromBottom(settingsFooterHeight), cancel, apply);
        check.setBounds(footer.removeFromLeft(settingsButtonWidth));
        area.removeFromBottom(Grid::padding);
        settingsPanel.setBounds(area);
        auto rows = settingsPanel.contentBounds();
        startup.setBounds(Grid::nextRow(rows));
        channel.setBounds(Grid::fieldBounds(Grid::nextRow(rows), channelLabel));
        notice.setBounds(Grid::nextRow(rows));
    }

private:
    bool save()
    {
        const UpdateSettings draft{startup.getToggleState(), channel.getSelectedId()};
        if (draft == initialSettings || saveUpdateSettings(preferencesFile, draft))
        {
            initialSettings = draft;
            return true;
        }
        warn(tr("Could not save software update settings."));
        return false;
    }

    void launch()
    {
        switch (launchVersionCheck(false, noticeLanguage))
        {
            case UpdateLaunch::started: close(); break;
            case UpdateLaunch::missing: warn(tr("Could not find uDAWUpdate.exe next to uDAW.")); break;
            case UpdateLaunch::failed: warn(tr("Could not start uDAWUpdate.exe.")); break;
        }
    }

    void warn(const juce::String& message)
    {
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                                              tr("Software Updates"), message, {}, this);
    }

    void close()
    {
        if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>())
            dialog->exitModalState(0);
    }

    juce::File preferencesFile;
    UpdateSettings initialSettings;
    juce::String noticeLanguage;
    SettingsPanel settingsPanel {"Updates"};
    juce::ToggleButton startup;
    juce::Label channelLabel, notice;
    juce::ComboBox channel;
    SettingsActionButton check {tr("Check now")}, cancel {tr("Cancel")}, apply {tr("Apply")};
};
}

bool checkForUpdatesAtStartup()
{
    return readUpdateSettings(updatePreferences()).checkAtStartup;
}

bool saveCheckForUpdatesAtStartup(bool enabled)
{
    return saveStartupSetting(updatePreferences(), enabled);
}

void startBackgroundUpdateCheck(const juce::String& language)
{
    static const auto checked = [&language] {
        migrateLegacyAutomaticMode(updatePreferences());
        if (checkForUpdatesAtStartup())
            launchVersionCheck(true, language);
        return true;
    }();
    juce::ignoreUnused(checked);
}

void showSoftwareUpdates(juce::Component& owner, const juce::String& language)
{
    const auto file = updatePreferences();
    launchSettingsDialog(std::make_unique<SoftwareUpdatesView>(readUpdateSettings(file), file, language),
                         owner, tr("Software Updates"));
}

#if defined(UDAW_ENABLE_TESTS)
void captureUpdates(DialogAudit& audit)
{
    SoftwareUpdatesView view({}, audit.folder.getChildFile("update-preferences.txt"));
    audit.capture("Software Updates", view);
}

bool testSoftwareUpdatesLayout(const juce::String& variant)
{
    const juce::TemporaryFile preferences(".txt");
    const auto file = preferences.getFile();
    const juce::TemporaryFile dialogPreferences(".txt");
    SoftwareUpdatesView actions({}, dialogPreferences.getFile());
    if (!actions.testStartupActions())
        return false;

    SoftwareUpdatesView view({}, file);
    if (!view.hasStandardLayout() || file.existsAsFile() ||
        !saveStartupSetting(file, false) || file.existsAsFile() ||
        !saveStartupSetting(file, true) || readUpdateSettings(file) != UpdateSettings{true, stableChannel} ||
        !file.replaceWithText("automatic\nbeta\n") ||
        readUpdateSettings(file) != UpdateSettings{true, 2})
        return false;
    migrateLegacyAutomaticMode(file);
    if (file.loadFileAsString() != "notify\nbeta\n" ||
        !saveStartupSetting(file, false) || readUpdateSettings(file) != UpdateSettings{false, 2} ||
        !saveStartupSetting(file, true) || readUpdateSettings(file) != UpdateSettings{true, 2})
        return false;

    const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_SOFTWARE_UPDATES_SCREENSHOT", {});
    if (path.isEmpty())
        return true;
    if (!juce::File::isAbsolutePath(path))
        return false;

    auto output = juce::File(path);
    if (variant.isNotEmpty())
        output = output.getSiblingFile(output.getFileNameWithoutExtension() + "-" + variant + ".png");
    auto stream = output.createOutputStream();
    SoftwareUpdatesView enabled({true, 2}, file);
    auto& visible = variant.isEmpty() ? view : enabled;
    const auto image = visible.createComponentSnapshot(visible.getLocalBounds(), true);
    return stream && stream->setPosition(0) && stream->truncate().wasOk() &&
           juce::PNGImageFormat().writeImageToStream(image, *stream);
}
#endif

}
#endif
