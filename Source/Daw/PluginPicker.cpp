#include "PluginPicker.h"
#include "PluginBrowser.h"
#include "PluginManagerView.h"

namespace studio
{
PluginPicker::PluginPicker(std::shared_ptr<PluginCatalog> installed) : catalog(std::move(installed))
{
    catalog->addChangeListener(this);
}

PluginPicker::~PluginPicker()
{
    catalog->removeChangeListener(this);
    if (window) window->closeButtonPressed();
}

void PluginPicker::open(juce::Component& anchor, Callbacks callbacks, int selectedBuiltIn)
{
    if (window && window->isShowing())
    {
        catalog->open();
        window->toFront(true);
        return;
    }

    const auto instrument = static_cast<bool>(callbacks.builtInChosen);
    auto form = std::make_unique<PluginBrowser>(instrument, selectedBuiltIn);
    const auto safe = juce::Component::SafePointer<PluginPicker>(this);
    const auto browser = juce::Component::SafePointer<PluginBrowser>(form.get());
    const auto target = juce::Component::SafePointer<juce::Component>(&anchor);
    form->managePlugins = [safe, browser] {
        if (safe && browser)
        {
            launchSettingsDialog(std::make_unique<PluginManagerView>(safe->catalog), *browser, tr("Manage Plug-ins"));
            safe->catalog->openManager();
        }
    };
    form->chosen = [safe, target, browser, instrument, callbacks = std::move(callbacks)]
        (juce::PluginDescription description, int builtIn) {
        if (!safe || !browser || !browser->isShowing()) return;
        if (!builtIn && !PluginCatalog::isEnabled(description))
        {
            browser->showStatus("Insert is not available. Open Manage Plug-ins.");
            return;
        }
        const auto complete = [safe, target, browser, builtIn, dispatch = callbacks](PluginSlot slot, const juce::String& error) {
            if (!safe || !browser || !browser->isShowing()) return;
            if (!builtIn && error.isEmpty() && !insertAvailable(slot))
            {
                browser->setLoading(false, tr(unavailableInsert));
                return;
            }
            if (error.isNotEmpty())
            {
                browser->setLoading(false, error);
                return;
            }
            if (auto* dialog = browser->findParentComponentOfClass<juce::DialogWindow>()) dialog->closeButtonPressed();
            if (!target || !target->isShowing())
            {
                if (dispatch.status) dispatch.status(tr("The plug-in picker closed. Open it again to add an insert."));
                return;
            }
            if (dispatch.status) dispatch.status({});
            if (builtIn && dispatch.builtInChosen) dispatch.builtInChosen(builtIn);
            else if (dispatch.chosen) dispatch.chosen(std::move(slot));
        };
        if (builtIn)
        {
            complete({}, {});
            return;
        }
        PluginSlot slot {description.name, description.createXml()->toString()};
        if (callbacks.sampleRate <= 0)
        {
            complete(std::move(slot), {});
            return;
        }
        browser->setLoading(true, trf("Loading plug-in {0}...", {description.name}));
        if (!loadPluginAsync(std::move(slot), callbacks.sampleRate, instrument,
                             [safe, browser, target] { return safe && browser && browser->isShowing() && target; }, complete))
            browser->setLoading(false, tr("Could not start plug-in loading."));
    };
    window = createSettingsDialog(std::move(form), *anchor.getTopLevelComponent(),
                                  tr(instrument ? "Choose an Instrument" : "Add a Plug-in"));
    const auto savedView = catalog->pickerState(instrument);
    restorePluginWindowPosition(*window, savedView.position);
    window->enterModalState(true, juce::ModalCallbackFunction::create(
        [browser, dialog = window, installed = catalog, instrument](int) {
        if (browser && dialog)
        {
            auto snapshot = browser->viewState();
            snapshot.position = dialog->getPosition();
            installed->pickerState(instrument) = std::move(snapshot);
        }
    }), true);
    catalog->open();
    syncCatalog();
    browser->restoreView(savedView);
    browser->focusSearch();
}
void PluginPicker::syncCatalog()
{
    if (!window || !window->isShowing()) return;
    auto* browser = static_cast<PluginBrowser*>(window->getContentComponent());
    browser->replaceCatalog(catalog->enabledEntries());
}
}
