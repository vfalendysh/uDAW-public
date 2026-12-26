#include "UiLanguage.h"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <locale>
#include <mutex>
#include <optional>
#include <stdexcept>

namespace studio
{
namespace
{
juce::var dictionary;
std::mutex dictionaryMutex;
juce::String currentLanguage = "en";
const juce::Identifier captionKey("englishCaption"), titleKey("englishTitle"), tooltipKey("englishTooltip");
const juce::Identifier titleCaseCaptionKey("titleCaseCaption");

juce::File localizationDirectory()
{
    return juce::File::getSpecialLocation(juce::File::currentExecutableFile).getSiblingFile("languages");
}

bool validLanguageCode(const juce::String& code)
{
    return code.isNotEmpty() && code.length() <= 32 &&
        code.containsOnly("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_");
}

juce::var readPack(const juce::File& directory, const juce::String& code)
{
    if (!validLanguageCode(code) || code.equalsIgnoreCase("en"))
        return {};
    return juce::JSON::parse(directory.getChildFile(code + ".json"));
}

juce::var readPreferredPack(const juce::File& directory, const juce::String& code)
{
    if (!validLanguageCode(code)) return {};
    if (const auto exact = readPack(directory, code); exact.isObject()) return exact;

    // Try an installed regional catalog before dropping its regional suffix.
    auto candidate = code.toLowerCase().replaceCharacter('_', '-');
    while (candidate.isNotEmpty())
    {
        if (candidate != code)
            if (const auto pack = readPack(directory, candidate); pack.isObject()) return pack;
        const auto separator = candidate.lastIndexOfChar('-');
        if (separator <= 0) break;
        candidate = candidate.substring(0, separator);
    }
    return {};
}

bool usableTranslation(const juce::var& value)
{
    return value.isString() && value.toString().trim().isNotEmpty();
}

std::vector<UiLanguagePack> discoverPacks(const juce::File& directory)
{
    std::vector<UiLanguagePack> languages {{"en", "English"}};
    for (const auto& file : directory.findChildFiles(juce::File::findFiles, false, "*.json"))
    {
        const auto code = file.getFileNameWithoutExtension();
        const auto pack = readPack(directory, code);
        if (const auto* strings = pack.getDynamicObject())
        {
            const auto& name = strings->getProperty("languageName");
            if (name.isString() && name.toString().trim().isNotEmpty())
                languages.push_back({code, name.toString().trim()});
        }
    }
    std::sort(languages.begin() + 1, languages.end(), [](const auto& first, const auto& second) {
        return first.name.compareIgnoreCase(second.name) < 0;
    });
    return languages;
}

juce::var dictionarySnapshot()
{
    const std::scoped_lock lock(dictionaryMutex);
    return dictionary;
}

void replaceDictionary(juce::var values)
{
    const std::scoped_lock lock(dictionaryMutex);
    dictionary = std::move(values);
}
}

std::vector<UiLanguagePack> availableUiLanguages() { return discoverPacks(localizationDirectory()); }

void setUiLanguage(const juce::String& code)
{
    if (code == currentLanguage)
        return;
    currentLanguage = code;
    replaceDictionary(readPreferredPack(localizationDirectory(), code));
}

juce::String tr(const juce::String& english)
{
    if (english.isEmpty())
        return english;
    const auto values = dictionarySnapshot();
    if (const auto* strings = values.getDynamicObject())
    {
        const auto& value = strings->getProperty(english);
        if (usableTranslation(value))
            return value.toString();
    }
    return english;
}

juce::String trf(const juce::String& english, std::initializer_list<juce::String> values)
{
    const auto format = [&](const juce::String& pattern) -> std::optional<juce::String> {
        juce::String output;
        output.preallocateBytes(pattern.getNumBytesAsUTF8());
        auto position = pattern.getCharPointer();
        std::uint64_t used = 0;
        while (!position.isEmpty())
        {
            const auto character = position.getAndAdvance();
            if (character == '{' && *position >= '0' && *position <= '9')
            {
                const auto index = static_cast<size_t>(position.getAndAdvance() - '0');
                if (*position != '}' || index >= values.size())
                    return {};
                ++position;
                output += values.begin()[index];
                used |= std::uint64_t{1} << index;
            }
            else
                output += character;
        }
        if (values.size() > 10 || used != (std::uint64_t{1} << values.size()) - 1)
            return {};
        return output;
    };
    if (auto localized = format(tr(english)))
        return *localized;
    return format(english).value_or(english);
}

juce::String menuCaption(const juce::String& english)
{
    const auto exact = tr(english);
    if (exact != english)
        return exact;
    const auto values = dictionarySnapshot();
    if (const auto* strings = values.getDynamicObject())
        for (const auto& entry : strings->getProperties())
            if (entry.name.toString().equalsIgnoreCase(english) && usableTranslation(entry.value))
                return entry.value.toString();
    if (english.endsWith("..."))
    {
        const auto title = english.dropLastCharacters(3);
        const auto translated = menuCaption(title);
        if (translated != title) return translated + "...";
    }
    return english;
}

juce::String nativeMenuText(const juce::String& english, juce::String* usedMnemonics)
{
    const auto source = english.upToFirstOccurrenceOf("\t", false, false);
    const auto name = source.removeCharacters("&");
    const auto translation = menuCaption(name);
    const auto marker = source.indexOfChar('&');
    if (translation == name && !usedMnemonics)
        return english;

    const auto shortcut = english.fromFirstOccurrenceOf("\t", true, false);
    if (marker < 0 || marker + 1 >= source.length())
        return translation.replace("&", "&&") + shortcut;

    const auto folded = translation.toLowerCase();
    auto selected = folded.indexOfChar(juce::CharacterFunctions::toLowerCase(source[marker + 1]));
    if (selected < 0 || (usedMnemonics && usedMnemonics->containsChar(folded[selected])))
        for (int i = 0; i < folded.length(); ++i)
            if (juce::CharacterFunctions::isLetterOrDigit(folded[i]) &&
                (!usedMnemonics || !usedMnemonics->containsChar(folded[i])))
            {
                selected = i;
                break;
            }
    if (selected < 0 || (usedMnemonics && usedMnemonics->containsChar(folded[selected])))
        return translation.replace("&", "&&") + shortcut;

    if (usedMnemonics) *usedMnemonics += folded[selected];
    return translation.substring(0, selected).replace("&", "&&") + "&" +
        translation.substring(selected).replace("&", "&&") + shortcut;
}

void setUiCaption(juce::Button& control, const juce::String& english)
{
    control.getProperties().set(captionKey, english);
    control.setButtonText(tr(english));
}

static juce::String localizedLabelCaption(const juce::Label& label, const juce::String& english)
{
    const auto caption = tr(english);
    if (!label.getProperties().contains(titleCaseCaptionKey))
        return caption;

    static const auto unicodeLocale = [] {
        try
        {
#if JUCE_WINDOWS
            return std::locale(".UTF8");
#elif JUCE_LINUX
            return std::locale("C.UTF-8");
#else
            return std::locale("en_US.UTF-8");
#endif
        }
        catch (const std::runtime_error&)
        {
            return std::locale::classic();
        }
    }();
    const auto& characterType = std::use_facet<std::ctype<wchar_t>>(unicodeLocale);
    const auto isWordCharacter = [&](juce::juce_wchar character) {
        return character <= std::numeric_limits<wchar_t>::max()
            && characterType.is(std::ctype_base::alnum, static_cast<wchar_t>(character));
    };

    juce::String result;
    bool startOfWord = true;
    const auto length = caption.length();
    auto characters = caption.getCharPointer();
    for (int index = 0; index < length; ++index)
    {
        const auto character = characters.getAndAdvance();
        const auto isLetterOrDigit = isWordCharacter(character);
        const auto isBrand = startOfWord && character == 'u' && caption.substring(index, index + 4) == "uDAW"
            && (index + 4 == length || !isWordCharacter(caption[index + 4]));
        result += juce::String::charToString(startOfWord && isLetterOrDigit && !isBrand
            ? static_cast<juce::juce_wchar>(characterType.toupper(static_cast<wchar_t>(character))) : character);
        if (character != '\'' && character != 0x2019)
            startOfWord = !isLetterOrDigit;
    }
    return result;
}

void setUiCaption(juce::Label& control, const juce::String& english)
{
    control.getProperties().set(captionKey, english);
    control.setText(localizedLabelCaption(control, english), juce::dontSendNotification);
}

void useUiCaptionTitleCase(juce::Label& control)
{
    control.getProperties().set(titleCaseCaptionKey, true);
    if (const auto* english = control.getProperties().getVarPointer(captionKey))
        control.setText(localizedLabelCaption(control, english->toString()), juce::dontSendNotification);
}

void setUiTitle(juce::Component& control, const juce::String& english)
{
    control.getProperties().set(titleKey, english);
    control.setTitle(tr(english));
}

void setUiTooltip(juce::Component& control, const juce::String& english)
{
    if (auto* tip = dynamic_cast<juce::SettableTooltipClient*>(&control))
    {
        control.getProperties().set(tooltipKey, english);
        tip->setTooltip(tr(english));
    }
}

void refreshUiTranslations(juce::Component& component)
{
    const auto& properties = component.getProperties();
    if (const auto* title = properties.getVarPointer(titleKey))
        component.setTitle(tr(title->toString()));
    if (const auto* caption = properties.getVarPointer(captionKey))
    {
        if (auto* button = dynamic_cast<juce::Button*>(&component))
            button->setButtonText(tr(caption->toString()));
        else if (auto* label = dynamic_cast<juce::Label*>(&component))
            label->setText(localizedLabelCaption(*label, caption->toString()), juce::dontSendNotification);
    }
    if (const auto* tooltip = properties.getVarPointer(tooltipKey))
        if (auto* tip = dynamic_cast<juce::SettableTooltipClient*>(&component))
            tip->setTooltip(tr(tooltip->toString()));
    for (auto* child : component.getChildren())
        refreshUiTranslations(*child);
}

#if defined(UDAW_ENABLE_TESTS)
bool testUiLanguages()
{
    const auto before = currentLanguage;
    const auto beforeDictionary = dictionarySnapshot();
    const juce::ScopeGuard restore{[&] { currentLanguage = before; replaceDictionary(beforeDictionary); }};
    setUiLanguage("en");
    if (tr("Settings") != "Settings" || nativeMenuText("&File") != "&File")
        return false;
    const auto packs = availableUiLanguages();
    const auto nameFor = [&](const juce::String& code) {
        for (const auto& pack : packs)
            if (pack.code == code)
                return pack.name;
        return juce::String{};
    };
    if (nameFor("fr") != juce::String(L"Fran\u00e7ais") || nameFor("es") != juce::String(L"Espa\u00f1ol") ||
        nameFor("uk") != juce::String(L"\u0423\u043a\u0440\u0430\u0457\u043d\u0441\u044c\u043a\u0430"))
        return false;
    juce::Label pluginHeading, ordinaryHeading;
    setUiCaption(pluginHeading, "uDAW de-esser and EQ");
    useUiCaptionTitleCase(pluginHeading);
    if (pluginHeading.getText() != "uDAW De-Esser And EQ")
        return false;
    setUiCaption(pluginHeading, "Pitch correction");
    setUiCaption(ordinaryHeading, "Pitch correction");
    if (pluginHeading.getText() != "Pitch Correction" || ordinaryHeading.getText() != "Pitch correction")
        return false;
    setUiLanguage("fr");
    refreshUiTranslations(pluginHeading);
    refreshUiTranslations(ordinaryHeading);
    if (pluginHeading.getText() != "Correction De La Justesse" ||
        ordinaryHeading.getText() != "Correction de la justesse")
        return false;
    setUiLanguage("en");
    constexpr auto rewindHint = "Back one bar. Hold to continue seeking.";
    juce::TextButton rewind;
    setUiTooltip(rewind, rewindHint);
    const auto referencePack = readPack(localizationDirectory(), "de");
    const auto* reference = referencePack.getDynamicObject();
    if (reference == nullptr)
        return false;
    const auto placeholderMask = [](const juce::String& pattern) -> std::optional<unsigned> {
        unsigned mask = 0;
        for (auto it = pattern.getCharPointer(); !it.isEmpty();)
        {
            if (it.getAndAdvance() != '{' || *it < '0' || *it > '9') continue;
            const auto index = static_cast<unsigned>(it.getAndAdvance() - '0');
            if (it.getAndAdvance() != '}') return {};
            mask |= 1u << index;
        }
        return mask;
    };
    for (size_t i = 1; i < legacyLanguageCodes.size(); ++i)
    {
        setUiLanguage(legacyLanguageCodes[i]);
        const auto values = dictionarySnapshot();
        const auto* pack = values.getDynamicObject();
        if (pack == nullptr || pack->getProperties().size() != reference->getProperties().size() ||
            tr("Settings") == "Settings" || tr("Smooth Animation") == "Smooth Animation" ||
            nativeMenuText("Save &Project...\tCtrl+S") == "Save &Project...\tCtrl+S" ||
            !nativeMenuText("Save &Project...\tCtrl+S").endsWith("\tCtrl+S") || tr("Untranslated test text") != "Untranslated test text")
            return false;
        for (const auto& entry : reference->getProperties())
        {
            const auto& value = pack->getProperty(entry.name);
            const auto source = placeholderMask(entry.name.toString());
            const auto translation = value.toString();
            if (!value.isString() || translation.trim().isEmpty() || !source || source != placeholderMask(translation))
            {
                std::fprintf(stderr, "Invalid %s translation for %s.\n",
                             legacyLanguageCodes[i], entry.name.toString().toRawUTF8());
                return false;
            }
        }
        juce::String usedMnemonics;
        for (const auto* title : {"&File", "&Edit", "&Track", "T&ransport", "&View", "&Help"})
        {
            const auto localized = nativeMenuText(title, &usedMnemonics);
            if (!localized.containsChar('&')) return false;
        }
        if (usedMnemonics.length() != 6 || menuCaption("Output control...") == "Output control..." ||
            tr("No edits were proposed.") == "No edits were proposed.")
            return false;
        refreshUiTranslations(rewind);
        if (rewind.getTooltip() == rewindHint || rewind.getTooltip() != tr(rewindHint) ||
            trf("Appended {0} to {1}.", {"Take {1}.wav", "Guitar"}) == "Appended Take {1}.wav to Guitar." ||
            !trf("Appended {0} to {1}.", {"Take {1}.wav", "Guitar"}).contains("Take {1}.wav"))
            return false;
        const auto gapCommand = nativeMenuText("Insert gap\tCtrl+Shift+G");
        if (gapCommand == "Insert gap\tCtrl+Shift+G" || !gapCommand.endsWith("\tCtrl+Shift+G") ||
            tr("Inserted timeline gap.") == "Inserted timeline gap." ||
            tr("Add insert") == "Add insert" || tr("No inserts") == "No inserts")
            return false;
        for (const auto* label : {"Spectral repair...", "Cue mixes...", "Song section launcher..."})
            if (menuCaption(label) == label)
                return false;
        if (menuCaption("Track to MIDI...") == "Track to MIDI..." || tr("Track to MIDI") == "Track to MIDI" ||
            tr("Convert unmuted audio on this track to a new instrument track.") ==
                "Convert unmuted audio on this track to a new instrument track.")
            return false;
        const auto midiCreated = trf("Created a MIDI track with {0} notes.", {"237"});
        if (midiCreated == "Created a MIDI track with 237 notes." || !midiCreated.contains("237"))
            return false;
        const auto model = trf("Inspired by {0}", {"Boss BD-2"});
        if (model == "Inspired by Boss BD-2" || !model.contains("Boss BD-2") ||
            tr("No capture loaded") == "No capture loaded" ||
            tr("Voice Changer presets") == "Voice Changer presets")
            return false;
        for (const auto* label : {"Reset range", "Load preset", "Save preset", "Diminished", "No chord"})
            if (tr(label) == label)
                return false;
    }
    const juce::TemporaryFile fixture("-languages");
    const auto directory = fixture.getFile();
    const auto newPack = directory.getChildFile("custom-test.json");
    const juce::ScopeGuard cleanup{[&] { newPack.deleteFile(); directory.deleteFile(); }};
    if (!directory.createDirectory().wasOk() ||
        !newPack.replaceWithText(R"({"languageName":"Custom Test","Settings":"Custom Settings","Route {0} to {1}":"To {1}, route {0}","Open {0}":"Open","Save":"   "})"))
        return false;
    const auto discovered = discoverPacks(directory);
    replaceDictionary(readPack(directory, "custom-test"));
    if (discovered.size() != 2 || discovered[1].code != "custom-test" || tr("Settings") != "Custom Settings" ||
        trf("Route {0} to {1}", {"A {1}", "B"}) != "To B, route A {1}" ||
        trf("Open {0}", {"Example"}) != "Open Example")
        return false;
    if (tr("Save") != "Save" || nativeMenuText("&save") != "&save") return false;
    replaceDictionary(readPreferredPack(directory, "CUSTOM_TEST-XY"));
    if (tr("Settings") != "Custom Settings") return false;
    replaceDictionary(readPreferredPack(directory, "missing"));
    if (tr("Settings") != "Settings") return false;
    replaceDictionary(readPreferredPack(localizationDirectory(), "fr"));
    const auto french = tr("Settings");
    replaceDictionary(readPreferredPack(localizationDirectory(), "fr_CA"));
    return french != "Settings" && tr("Settings") == french;
}
#endif

}
