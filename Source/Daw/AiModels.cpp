#include "AiModels.h"
#include "AiLimits.h"
#include <juce_events/juce_events.h>

namespace ai
{
namespace
{
juce::var field(const juce::var& value, const char* name)
{
    const auto* object = value.getDynamicObject();
    return object ? object->getProperty(name) : juce::var{};
}

juce::String nextPage(Provider provider, const juce::var& page)
{
    if (provider == Provider::gemini)
        return field(page, "nextPageToken").toString();
    if (provider == Provider::claude && static_cast<bool>(field(page, "has_more")))
        return field(page, "last_id").toString();
    return {};
}

bool appendModels(Provider provider, const juce::var& page, juce::StringArray& names)
{
    const auto result = field(page, provider == Provider::gemini || provider == Provider::grok ? "models" : "data");
    const auto* models = result.getArray();
    if (!models)
        return false;
    for (const auto& model : *models)
    {
        auto id = field(model, "id").toString();
        if (provider == Provider::gemini)
        {
            const auto methods = field(model, "supportedGenerationMethods");
            const auto* supported = methods.getArray();
            if (!supported || !supported->contains(juce::var("generateContent")))
                continue;
            id = field(model, "name").toString().fromFirstOccurrenceOf("models/", false, false);
        }
        if (!validModel(id) || id.containsAnyOf(" \r\n") || id.containsIgnoreCase("embedding") ||
            id.containsIgnoreCase("realtime") || id.containsIgnoreCase("transcribe") ||
            id.containsIgnoreCase("-audio") || id.containsIgnoreCase("-tts") ||
            id.startsWithIgnoreCase("gpt-image") || id.startsWithIgnoreCase("dall-e") ||
            id.startsWithIgnoreCase("sora") || id.startsWithIgnoreCase("whisper") ||
            id.startsWithIgnoreCase("omni-moderation") || id.containsIgnoreCase("image-generation"))
            continue;
        names.addIfNotAlreadyThere(id);
    }
    return true;
}

ModelList loadModels(Provider provider, const juce::String& key)
{
    if (provider == Provider::none || !validKey(key))
        return {{}, "Paste a provider API key first."};
    juce::String endpoint, headers;
    switch (provider)
    {
        case Provider::openai: endpoint = "https://api.openai.com/v1/models"; break;
        case Provider::gemini: endpoint = "https://generativelanguage.googleapis.com/v1beta/models"; break;
        case Provider::grok: endpoint = "https://api.x.ai/v1/language-models"; break;
        case Provider::claude: endpoint = "https://api.anthropic.com/v1/models"; break;
        default: return {{}, "Choose an AI provider first."};
    }
    if (provider == Provider::gemini)
        headers = "x-goog-api-key: " + key + "\r\n";
    else
        headers = "Authorization: Bearer " + key + "\r\n";
    if (provider == Provider::claude)
        headers += "anthropic-version: 2026-10-21\r\n";

    ModelList result;
    juce::String cursor;
    for (int page = 0; page < 8; ++page)
    {
        auto url = juce::URL(endpoint);
        if (provider == Provider::gemini)
        {
            url = url.withParameter("pageSize", "100");
            if (cursor.isNotEmpty()) url = url.withParameter("pageToken", cursor);
        }
        else if (provider == Provider::claude)
        {
            url = url.withParameter("limit", "100");
            if (cursor.isNotEmpty()) url = url.withParameter("after_id", cursor);
        }
        int status = 0;
        juce::StringPairArray responseHeaders;
        auto stream = url.createInputStream(juce::URL::InputStreamOptions(juce::URL::ParameterHandling::inAddress)
            .withHttpRequestCmd("GET").withExtraHeaders(headers).withNumRedirectsToFollow(0)
            .withConnectionTimeoutMs(15000).withStatusCode(&status).withResponseHeaders(&responseHeaders));
        if (status == 429)
        {
            juce::MemoryOutputStream error;
            constexpr int maxErrorBytes = 256 * 1024;
            if (stream && error.writeFromInputStream(*stream, maxErrorBytes + 1) <= maxErrorBytes)
                return {{}, limitMessage(error.toString(), responseHeaders)};
            return {{}, limitMessage({}, responseHeaders)};
        }
        if (status == 401 || status == 403)
            return {{}, "That key could not list models. Check its provider and permissions."};
        if (!stream || status < 200 || status >= 300)
            return {{}, status == 0 ? "Could not reach the provider to load models."
                                    : "Model lookup returned HTTP " + juce::String(status) + "."};
        juce::MemoryOutputStream bytes;
        constexpr int limit = 2 * 1024 * 1024;
        if (bytes.writeFromInputStream(*stream, limit + 1) > limit)
            return {{}, "The provider returned a model list that is too large."};
        const auto parsed = juce::JSON::parse(bytes.toString());
        if (!appendModels(provider, parsed, result.names))
            return {{}, "The provider returned an unreadable model list."};
        const auto token = nextPage(provider, parsed);
        if (token.isEmpty() || token == cursor || token.length() > 1024)
            break;
        cursor = token;
    }
    result.names.sortNatural();
    if (result.names.isEmpty())
        result.error = "No text models were available. You can enter a model ID manually.";
    return result;
}
}

const char* keyPage(Provider provider)
{
    switch (provider)
    {
        case Provider::openai: return "https://platform.openai.com/api-keys";
        case Provider::gemini: return "https://aistudio.google.com/apikey";
        case Provider::grok: return "https://console.x.ai/team/default/api-keys";
        case Provider::claude: return "https://platform.claude.com/settings/keys";
        default: return "";
    }
}

void fetchModels(Provider provider, juce::String key, std::function<void(ModelList)> finished)
{
    const auto callback = std::make_shared<std::function<void(ModelList)>>(std::move(finished));
    const auto deliver = [callback](ModelList result) {
        juce::MessageManager::callAsync([callback, result = std::move(result)]() mutable { (*callback)(std::move(result)); });
    };
    if (!juce::Thread::launch([provider, key = std::move(key), deliver] {
        try { deliver(loadModels(provider, key)); }
        catch (const std::exception&) { deliver({{}, "Could not load the model list."}); }
    })) deliver({{}, "Could not start the model lookup."});
}

#if defined(UDAW_ENABLE_TESTS)
bool testModelCatalog()
{
    juce::StringArray names;
    if (!appendModels(Provider::openai, juce::JSON::parse(R"json({"data":[{"id":"gpt-test"},{"id":"gpt-image-test"}]})json"), names) ||
        names != juce::StringArray{"gpt-test"})
        return false;
    names.clear();
    const auto gemini = juce::JSON::parse(R"json({"nextPageToken":"next","models":[
      {"name":"models/gemini-test","supportedGenerationMethods":["generateContent"]},
      {"name":"models/text-other","supportedGenerationMethods":["embedContent"]}]})json");
    return appendModels(Provider::gemini, gemini, names) && names == juce::StringArray{"gemini-test"} &&
           nextPage(Provider::gemini, gemini) == "next";
}
#endif

}
