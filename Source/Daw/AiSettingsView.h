#pragma once

#include "TimelineControls.h"
#include "AiCommand.h"
#include "AiModels.h"
#include "../Shared/Ui/SettingsPanel.h"

namespace studio
{
class AiSettingsView final : public juce::Component
{
public:
    explicit AiSettingsView(ai::Settings initial) : draft(std::move(initial))
    {
        addAndMakeVisible(providerPanel);
        setUiCaption(debugMode, "Enable debug mode");
        setUiTitle(debugMode, "Enable debug mode");
        setUiTooltip(debugMode, "Click an AI reply to inspect its request JSON and response. Kept in this chat only.");
        debugMode.setColour(juce::ToggleButton::textColourId, text);
        debugMode.setColour(juce::ToggleButton::tickColourId, accent);
        debugMode.setToggleState(draft.debugMode, juce::dontSendNotification);
        debugMode.onClick = [this] { draft.debugMode = debugMode.getToggleState(); };
        providerPanel.addAndMakeVisible(debugMode);
        SettingsPanel::styleChoice(provider, "AI provider");
        for (int i = 0; i < static_cast<int>(ai::providerNames.size()); ++i)
            provider.addItem(tr(ai::providerNames[static_cast<size_t>(i)]), i + 1);
        provider.setSelectedId(static_cast<int>(draft.provider) + 1, juce::dontSendNotification);
        provider.onChange = [this] {
            rememberFields();
            draft.provider = static_cast<ai::Provider>(provider.getSelectedId() - 1);
            invalidateModelList();
            showFields();
        };
        providerPanel.addAndMakeVisible(provider);
        for (auto* label : {&providerLabel, &modelLabel, &keyLabel, &status})
        {
            SettingsPanel::styleLabel(*label, label->getText());
            providerPanel.addAndMakeVisible(*label);
        }
        status.setColour(juce::Label::textColourId, secondary);
        SettingsPanel::styleLabel(notice, notice.getText());
        notice.setColour(juce::Label::textColourId, secondary);
        addAndMakeVisible(notice);
        for (auto* field : {&model, &key})
            providerPanel.addAndMakeVisible(*field);
        setUiTitle(model, "Model ID");
        model.setInputRestrictions(120);
        setUiTitle(key, "Provider API key");
        key.setInputRestrictions(1024);
        key.setPasswordCharacter(0x2022);
        key.onTextChange = [this] { invalidateModelList(); };
        for (auto* button : {&test, &clear, &openKeyPage, &models})
        {
            styleButton(*button);
            providerPanel.addAndMakeVisible(*button);
        }
        clear.onClick = [this] {
            const auto index = static_cast<size_t>(draft.provider);
            removeKey[index] = !removeKey[index];
            key.clear();
            invalidateModelList();
            showKeyState();
        };
        openKeyPage.onClick = [this] {
            if (!ai::usesApiKey(draft.provider))
                return;
            if (key.isEnabled()) key.grabKeyboardFocus();
            if (juce::URL(ai::keyPage(draft.provider)).launchInDefaultBrowser())
                showStatus("Create a key in your browser, then paste it here.");
            else
                showStatus("Could not open the provider's key page.");
        };
        models.onClick = [this] { if (catalog.isEmpty()) loadModelList(); else chooseModel(); };
        test.onClick = [this] { testConnection(); };
        showFields();
    }

    juce::String save(ai::Settings& settings, const std::function<bool()>& savePreferences)
    {
        rememberFields();
        if ((ai::usesApiKey(draft.provider) || draft.model().isNotEmpty()) && !ai::validModel(draft.model()))
            return "Enter a valid model ID in the AI tab.";
        for (size_t i = 1; i < pendingKeys.size(); ++i)
            if (pendingKeys[i].isNotEmpty() && !ai::validKey(pendingKeys[i]))
                return "Check the API key for " + juce::String(ai::providerNames[i]) + ".";
        std::array<juce::String, ai::providerNames.size()> previousKeys;
        std::array<bool, ai::providerNames.size()> updated {};
        for (size_t i = 1; i < pendingKeys.size(); ++i)
            if (removeKey[i] || pendingKeys[i].isNotEmpty())
            {
                auto previous = ai::readStoredKey(static_cast<ai::Provider>(i));
                if (!previous)
                    return "Windows could not read the saved API key for " + juce::String(ai::providerNames[i]) + ".";
                previousKeys[i] = std::move(*previous);
            }
        const auto rollback = [&](juce::String error) {
            for (size_t i = 1; i < updated.size(); ++i)
                if (updated[i] && !ai::saveKey(static_cast<ai::Provider>(i), previousKeys[i]))
                    error += " Could not restore the previous key for " + juce::String(ai::providerNames[i]) + ".";
            return error;
        };
        for (size_t i = 1; i < pendingKeys.size(); ++i)
        {
            if (!removeKey[i] && pendingKeys[i].isEmpty()) continue;
            const auto nextKey = removeKey[i] ? juce::String{} : pendingKeys[i];
            if (nextKey == previousKeys[i]) continue;
            if (!ai::saveKey(static_cast<ai::Provider>(i), nextKey))
                return rollback("Windows could not update the API key for " + juce::String(ai::providerNames[i]) + ".");
            updated[i] = true;
        }
        try
        {
            settings = draft;
            if (savePreferences()) return {};
        }
        catch (const std::exception&) {}
        return rollback("Could not save settings.");
    }

    int minimumContentHeight() const
    {
        return SettingsPanel::heightForRows(5) + (status.getText().isNotEmpty() ? 2 * SettingsPanel::rowHeight + SettingsPanel::padding : 0)
             + SettingsPanel::padding + noticeHeight;
    }

    std::function<void()> contentHeightChanged;

    void resized() override
    {
        using Grid = SettingsPanel;
        auto area = getLocalBounds();
        const auto hasStatus = status.getText().isNotEmpty();
        const auto statusHeight = hasStatus ? 2 * Grid::rowHeight + Grid::padding : 0;
        providerPanel.setBounds(area.removeFromTop(Grid::heightForRows(5) + statusHeight));
        auto rows = providerPanel.contentBounds();
        const auto row = [&](juce::Label& label, juce::Component& field, juce::TextButton* action = nullptr) {
            auto line = Grid::fieldBounds(Grid::nextRow(rows), label);
            if (action)
            {
                action->setBounds(line.removeFromRight(116));
                line.removeFromRight(Grid::padding);
            }
            field.setBounds(line);
        };
        row(providerLabel, provider, &openKeyPage);
        row(keyLabel, key, &clear);
        row(modelLabel, model, &models);
        debugMode.setBounds(Grid::nextRow(rows).withTrimmedLeft(Grid::labelWidth + Grid::padding));
        auto actions = Grid::nextRow(rows).withTrimmedLeft(Grid::labelWidth + Grid::padding);
        test.setBounds(actions.removeFromLeft(126));
        status.setVisible(hasStatus);
        if (hasStatus)
            status.setBounds(Grid::nextRow(rows, 2 * Grid::rowHeight));
        area.removeFromTop(Grid::padding);
        notice.setBounds(area.withTrimmedLeft(Grid::padding).withTrimmedRight(Grid::padding).removeFromTop(noticeHeight));
    }

private:
    static constexpr int noticeHeight = 58;
    void showStatus(const juce::String& message)
    {
        status.setText(message, juce::dontSendNotification);
        if (contentHeightChanged) contentHeightChanged();
        resized();
    }

    void rememberFields()
    {
        const auto index = static_cast<size_t>(draft.provider);
        if (index == 0)
            return;
        draft.models[index] = model.getText().trim();
        if (ai::usesApiKey(draft.provider)) pendingKeys[index] = key.getText().trim();
    }

    void showFields()
    {
        const auto index = static_cast<size_t>(draft.provider);
        model.setEnabled(index != 0);
        const auto api = ai::usesApiKey(draft.provider);
        openKeyPage.setEnabled(api);
        models.setEnabled(api && !loadingModels);
        test.setEnabled(index != 0 && !testing);
        const auto cli = draft.provider == ai::Provider::codexCli;
        model.setTextToShowWhenEmpty(cli ? tr("Use Codex default") : juce::String(ai::defaultModels[index]), secondary);
        setUiCaption(notice, cli ? "Codex CLI uses your existing login. Codex receives the prompt and project details."
                                 : "When you send a command, the provider receives your prompt and track and clip details. Audio stays on this computer.");
        model.setText(draft.models[index], false);
        key.setText(pendingKeys[index], false);
        showStatus({});
        showKeyState();
    }

    void showKeyState()
    {
        const auto index = static_cast<size_t>(draft.provider);
        const bool stored = ai::readKey(draft.provider).isNotEmpty();
        key.setEnabled(ai::usesApiKey(draft.provider) && !removeKey[index]);
        clear.setEnabled(stored);
        setUiCaption(clear, removeKey[index] ? "Keep saved key" : "Remove saved key");
        key.setTextToShowWhenEmpty(draft.provider == ai::Provider::codexCli ? tr("Uses Codex login") :
                                   removeKey[index] ? "Removed when you apply" :
                                   stored ? "Saved in Windows" : "Paste your API key", secondary);
    }

    void testConnection()
    {
        rememberFields();
        const auto index = static_cast<size_t>(draft.provider);
        auto secret = pendingKeys[index];
        if (secret.isEmpty() && !removeKey[index])
            secret = ai::readKey(draft.provider);
        if ((ai::usesApiKey(draft.provider) && (!ai::validKey(secret) || !ai::validModel(draft.model()))) ||
            (draft.provider == ai::Provider::codexCli && draft.model().isNotEmpty() && !ai::validModel(draft.model())))
        {
            showStatus("Enter a model ID and API key first.");
            return;
        }
        testing = true;
        test.setEnabled(false);
        showStatus("Testing connection...");
        ai::request(draft, std::move(secret), "Reply with the single word OK.",
            [safe = juce::Component::SafePointer<AiSettingsView>(this), checked = draft,
             checkedKey = pendingKeys[index], checkedRemoval = removeKey[index]](ai::Reply reply) {
                if (auto* page = safe.getComponent())
                {
                    page->testing = false;
                    page->test.setEnabled(page->draft.provider != ai::Provider::none);
                    page->rememberFields();
                    const auto checkedIndex = static_cast<size_t>(checked.provider);
                    if (page->draft == checked && page->pendingKeys[checkedIndex] == checkedKey &&
                        page->removeKey[checkedIndex] == checkedRemoval)
                        page->showStatus(reply.error.isEmpty() ? "Connection confirmed." : reply.error);
                    else if (page->status.getText() == "Testing connection...")
                        page->showStatus({});
                }
            }, true);
    }

    void invalidateModelList()
    {
        ++modelRequest;
        catalog.clear();
        loadingModels = false;
        setUiCaption(models, "Load models");
        models.setEnabled(ai::usesApiKey(draft.provider));
    }

    void loadModelList()
    {
        rememberFields();
        const auto index = static_cast<size_t>(draft.provider);
        auto secret = pendingKeys[index];
        if (secret.isEmpty() && !removeKey[index])
            secret = ai::readKey(draft.provider);
        if (!ai::validKey(secret))
        {
            showStatus("Paste an API key before loading models.");
            return;
        }
        const auto current = ++modelRequest;
        loadingModels = true;
        models.setEnabled(false);
        showStatus("Loading available models...");
        ai::fetchModels(draft.provider, std::move(secret),
            [safe = juce::Component::SafePointer<AiSettingsView>(this), current](ai::ModelList result) {
                if (auto* page = safe.getComponent(); page && page->modelRequest == current)
                {
                    page->loadingModels = false;
                    page->models.setEnabled(true);
                    page->catalog = std::move(result.names);
                    if (page->catalog.isEmpty())
                        page->showStatus(result.error);
                    else
                    {
                        page->showStatus("Choose a model for uDAW's commands.");
                        setUiCaption(page->models, "Choose model");
                        page->chooseModel();
                    }
                }
            });
    }

    void chooseModel()
    {
        UiMenu menu;
        menu.addItem(1, "Refresh model list");
        menu.addSeparator();
        menu.addSeparator();
        const auto current = model.getText().trim();
        const auto suggested = juce::String(ai::defaultModels[static_cast<size_t>(draft.provider)]);
        for (int i = 0; i < catalog.size(); ++i)
            menu.addItem(i + 2, catalog[i], true, catalog[i] == (current.isEmpty() ? suggested : current));
        menu.showMenuAsync(juce::PopupMenu::Options{}.withTargetComponent(models).withMaximumNumColumns(1),
            [safe = juce::Component::SafePointer<AiSettingsView>(this), currentRequest = modelRequest](int selected) {
                if (auto* page = safe.getComponent(); page && page->modelRequest == currentRequest)
                {
                    if (selected == 1)
                        page->loadModelList();
                    else if (selected >= 2 && selected - 2 < page->catalog.size())
                    {
                        page->model.setText(page->catalog[selected - 2], false);
                        page->showStatus("Model selected. Test the connection or apply the settings.");
                    }
                }
            });
    }

    ai::Settings draft;
    std::array<juce::String, ai::providerNames.size()> pendingKeys;
    std::array<bool, ai::providerNames.size()> removeKey {};
    juce::ComboBox provider;
    juce::ToggleButton debugMode;
    SettingsTextEditor model, key;
    juce::TextButton test {"Test connection"}, clear {"Remove saved key"}, openKeyPage {"Open key page"}, models {"Load models"};
    juce::Label providerLabel {{}, "Provider"}, modelLabel {{}, "Model ID"}, keyLabel {{}, "API key"}, status,
        notice {{}, "When you send a command, the provider receives your prompt and track and clip details. Audio stays on this computer."};
    SettingsPanel providerPanel {"Provider configuration"};
    juce::StringArray catalog;
    uint64_t modelRequest = 0;
    bool testing = false, loadingModels = false;
};
}
