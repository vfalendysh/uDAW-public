#include "AiCommand.h"
#include "AiLimits.h"
#include "../Shared/Ui/UiLanguage.h"

#if JUCE_WINDOWS
 #include <windows.h>
 #include <wincred.h>
#endif
#include "CodexCli.h"

namespace ai
{
namespace
{
juce::var object(std::initializer_list<std::pair<const char*, juce::var>> fields)
{
    juce::var result(new juce::DynamicObject);
    for (const auto& [key, value] : fields)
        result.getDynamicObject()->setProperty(key, value);
    return result;
}

juce::var field(const juce::var& parent, const char* key)
{
    const auto* result = parent.getDynamicObject();
    return result ? result->getProperty(key) : juce::var{};
}

juce::String joinText(const juce::var& blocks, const char* expectedType = nullptr)
{
    juce::String result;
    if (const auto* array = blocks.getArray())
        for (const auto& block : *array)
            if (expectedType == nullptr || field(block, "type").toString() == expectedType)
                result += field(block, "text").toString();
    return result;
}

juce::String content(Provider provider, const juce::var& response)
{
    if (provider == Provider::claude)
        return joinText(field(response, "content"), "text");
    if (provider == Provider::gemini)
    {
        const auto candidates = field(response, "candidates");
        if (const auto* array = candidates.getArray(); array && !array->isEmpty())
        {
            const auto parts = field(field(array->getFirst(), "content"), "parts");
            juce::String result;
            if (const auto* items = parts.getArray())
                for (const auto& part : *items)
                    if (!static_cast<bool>(field(part, "thought")))
                        result += field(part, "text").toString();
            return result;
        }
        return {};
    }
    const auto output = field(response, "output");
    juce::String result;
    if (const auto* array = output.getArray())
        for (const auto& item : *array)
            if (field(item, "type").toString() == "message")
                result += joinText(field(item, "content"), "output_text");
    return result;
}

Reply decodeReply(Provider provider, const juce::var& response)
{
    constexpr auto truncated = "The AI provider ran out of response space. Try a smaller edit.";
    constexpr auto declined = "The AI provider declined this request.";
    constexpr auto unfinished = "The AI provider did not complete the response. Try again.";
    if (provider == Provider::claude)
    {
        const auto reason = field(response, "stop_reason").toString();
        if (reason == "max_tokens" || reason == "model_context_window_exceeded") return {{}, truncated};
        if (reason == "refusal") return {{}, declined};
        if (reason == "pause_turn" || reason == "tool_use") return {{}, unfinished};
    }
    else if (provider == Provider::gemini)
    {
        const auto blocked = field(field(response, "promptFeedback"), "blockReason").toString();
        if (blocked.isNotEmpty() && blocked != "BLOCK_REASON_UNSPECIFIED") return {{}, declined};
        const auto candidates = field(response, "candidates");
        if (const auto* array = candidates.getArray(); array && !array->isEmpty())
        {
            const auto reason = field(array->getFirst(), "finishReason").toString();
            if (reason == "MAX_TOKENS" || reason == "CONTINUATION") return {{}, truncated};
            if (reason == "SAFETY" || reason == "RECITATION" || reason == "BLOCKLIST" || reason == "PROHIBITED_CONTENT" ||
                reason == "SPII" || reason == "ESCALATION") return {{}, declined};
            if (reason.isNotEmpty() && reason != "STOP" && reason != "FINISH_REASON_UNSPECIFIED") return {{}, unfinished};
        }
    }
    else
    {
        const auto status = field(response, "status").toString();
        const auto reason = field(field(response, "incomplete_details"), "reason").toString();
        if (reason == "max_output_tokens") return {{}, truncated};
        if (reason == "content_filter") return {{}, declined};
        if (status.isNotEmpty() && status != "completed") return {{}, unfinished};
        const auto output = field(response, "output");
        if (const auto* messages = output.getArray())
            for (const auto& message : *messages)
            {
                const auto blocks = field(message, "content");
                if (const auto* parts = blocks.getArray())
                    for (const auto& part : *parts)
                        if (field(part, "type").toString() == "refusal") return {{}, declined};
            }
    }
    const auto text = content(provider, response).trim();
    if (text.isEmpty()) return {{}, "The provider returned no text. Try a different model or a shorter request."};
    return {text, {}};
}

enum class RequestKind { test, edit, arrange };

int outputLimit(Provider provider, RequestKind kind)
{
    // Compact section plans need less headroom than arbitrary edit batches. A large
    // max_output_tokens can exhaust an OpenAI per-minute allowance on its own.
    if (kind == RequestKind::test || (kind == RequestKind::arrange && provider == Provider::openai)) return 4096;
    return 16000;
}

// Keep the changing user command outside cache writes. Older models use
// implicit caching and do not accept the explicit breakpoint fields.
void addCacheBoundary(juce::var& body, const juce::String& model, const juce::String& prompt, RequestKind kind)
{
    if (kind == RequestKind::test || !(model.startsWith("gpt-6.") || model.startsWith("gpt-6-") ||
        (model.startsWith("gpt-5.") && model.substring(6).getIntValue() >= 6))) return;

    const auto split = prompt.indexOfChar('\n');
    if (split < 0) return;
    const auto payload = juce::JSON::parse(prompt.substring(split + 1));
    if (!payload.isObject()) return;
    juce::var reference(new juce::DynamicObject), current(new juce::DynamicObject);
    for (const auto& entry : payload.getDynamicObject()->getProperties())
    {
        const bool stable = kind == RequestKind::arrange
            ? entry.name != juce::Identifier("request") && entry.name != juce::Identifier("recentConversation")
            : entry.name == juce::Identifier("menuCommands") || entry.name == juce::Identifier("pluginCatalog") ||
              entry.name == juce::Identifier("pedalboardLibrary") || entry.name == juce::Identifier("pedalboardPatches");
        (stable ? reference : current).getDynamicObject()->setProperty(entry.name, entry.value);
    }
    if (!current.getDynamicObject()->hasProperty("request")) return;
    const auto prefix = prompt.substring(0, split + 1) + juce::JSON::toString(reference, true);
    if (prefix.length() < 4096) return;
    const auto mode = object({{"mode", "explicit"}});
    const juce::Array<juce::var> blocks {
        object({{"type", "input_text"}, {"text", prefix}, {"prompt_cache_breakpoint", mode}}),
        object({{"type", "input_text"}, {"text", "\n" + juce::JSON::toString(current, true)}})
    };
    body.getDynamicObject()->setProperty("input", juce::Array<juce::var>{object({{"role", "user"}, {"content", blocks}})});
    body.getDynamicObject()->setProperty("prompt_cache_options", mode);
}

Reply send(const Settings& settings, const juce::String& key, const juce::String& prompt, RequestKind kind)
{
    if (settings.provider == Provider::codexCli)
        return sendCodexCli(settings, prompt, kind == RequestKind::test);
    const auto model = settings.model();
    if (settings.provider == Provider::none || !validKey(key) || !validModel(model) ||
        (settings.provider == Provider::gemini && model.containsChar(':')))
        return {{}, "Set a valid model and API key in Settings > AI."};

    const auto messages = juce::Array<juce::var>{object({{"role", "user"}, {"content", prompt}})};
    auto headers = juce::String("Content-Type: application/json\r\n");
    juce::String endpoint;
    juce::var body;
    const auto test = kind == RequestKind::test;
    const auto tokenBudget = outputLimit(settings.provider, kind);
    switch (settings.provider)
    {
        case Provider::gemini:
            endpoint = "https://generativelanguage.googleapis.com/v1beta/models/" + model + ":generateContent";
            headers += "x-goog-api-key: " + key + "\r\n";
            body = object({{"contents", juce::Array<juce::var>{object({{"parts", juce::Array<juce::var>{
                               object({{"text", prompt}})}}})}},
                           {"generationConfig", object({{"responseMimeType", test ? "text/plain" : "application/json"},
                                                        {"maxOutputTokens", tokenBudget}})}});
            break;
        case Provider::claude:
            endpoint = "https://api.anthropic.com/v1/messages";
            headers += "Authorization: Bearer " + key + "\r\nanthropic-version: 2026-10-21\r\n";
            body = object({{"model", model}, {"max_tokens", tokenBudget}, {"messages", messages}});
            break;
        case Provider::openai:
        case Provider::grok:
            endpoint = settings.provider == Provider::openai ? "https://api.openai.com/v1/responses"
                                                            : "https://api.x.ai/v1/responses";
            headers += "Authorization: Bearer " + key + "\r\n";
            body = object({{"model", model}, {"input", messages}, {"store", false}, {"max_output_tokens", tokenBudget}});
            if (settings.provider == Provider::openai) addCacheBoundary(body, model, prompt, kind);
            break;
        default: return {{}, "Choose an AI provider in Settings."};
    }

    const auto requestBody = juce::JSON::toString(body, true);
    int status = 0;
    juce::StringPairArray responseHeaders;
    auto stream = juce::URL(endpoint).withPOSTData(requestBody).createInputStream(
        juce::URL::InputStreamOptions(juce::URL::ParameterHandling::inPostData).withHttpRequestCmd("POST")
            .withExtraHeaders(headers).withNumRedirectsToFollow(0).withConnectionTimeoutMs(25000).withStatusCode(&status)
            .withResponseHeaders(&responseHeaders));

    constexpr int responseLimit = 256 * 1024;
    const auto capture = settings.debugMode && !test;
    const auto ok = stream && status >= 200 && status < 300;
    juce::MemoryOutputStream bytes;
    const auto oversized = stream && (ok || capture || status == 429) &&
        bytes.writeFromInputStream(*stream, responseLimit + 1) > responseLimit;
    if (oversized) bytes.setPosition(responseLimit);
    juce::String responseBody;
    if (oversized)
        responseBody = juce::String::fromUTF8(static_cast<const char*>(bytes.getData()), responseLimit) + "\n[Response truncated]";
    else
        responseBody = bytes.toString();

    Reply reply;
    if (status == 401 || status == 403)
        reply.error = "The provider rejected the API key or denied access to this model.";
    else if (status == 429)
        reply.error = limitMessage(oversized ? juce::String{} : responseBody, responseHeaders);
    else if (status == 400 || status == 404)
        reply.error = "The provider rejected the request. Check the model ID and its API access.";
    else if (!ok)
        reply.error = status == 0 ? "Could not reach the provider. Check your connection."
                                  : "The provider returned HTTP " + juce::String(status) + ".";
    else if (oversized)
        reply.error = "The provider response was too large.";
    else
        reply = decodeReply(settings.provider, juce::JSON::parse(responseBody));

    if (capture)
        reply.trace = ApiTrace{requestBody.replace(key, "[redacted]"), responseBody.replace(key, "[redacted]"), status};
    return reply;
}

#if JUCE_WINDOWS
std::wstring credentialName(Provider provider)
{
    const auto name = L"uDAW/AI/" + std::to_wstring(static_cast<int>(provider));
    return name;
}
#endif
}

juce::String limitMessage(const juce::String& body, const juce::StringPairArray& headers)
{
    // Never echo free-form server text, prompts, credentials or account IDs into chat.
    const auto error = field(juce::JSON::parse(body), "error");
    const auto code = field(error, "code").toString();
    const auto type = field(error, "type").toString();
    if (code == "credit_balance_exhausted") return studio::tr("API credits exhausted. Check billing.");
    if (code == "organization_spend_limit_exceeded") return studio::tr("Check the organization’s API spending limit.");
    if (code == "project_spend_limit_exceeded") return studio::tr("Check the API project’s spending limit.");
    if (code == "api_key_spend_limit_exceeded") return studio::tr("Check this API key’s spending limit.");
    if (code == "organization_usage_limit_exceeded") return studio::tr("Check the organization’s API usage limit.");
    if (code == "insufficient_quota" || type == "insufficient_quota" || code == "billing_hard_limit_reached")
        return studio::tr("API quota exhausted. Check billing and usage limits.");

    const auto delay = headers["Retry-After"].trim();
    if (delay.isNotEmpty() && delay.length() <= 9 && delay.containsOnly("0123456789") && delay.getIntValue() > 0)
        return studio::trf("API rate limit. Retry after {0} s.", {juce::String(delay.getIntValue())});
    if (code == "rate_limit_exceeded" || code == "slow_down" || type == "rate_limit_error")
        return studio::tr("API rate limit. Wait before retrying or check model limits.");
    return studio::tr("HTTP 429. Check API rate limits and billing.");
}

bool validKey(const juce::String& key)
{
    if (key.isEmpty() || key.length() > 1024)
        return false;
    for (const auto letter : key)
        if (letter < 33 || letter > 126)
            return false;
    return true;
}

bool validModel(const juce::String& model)
{
    return model.isNotEmpty() && model.length() <= 120 &&
           model.containsOnly("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-:");
}

std::optional<juce::String> readStoredKey(Provider provider)
{
#if JUCE_WINDOWS
    if (!usesApiKey(provider))
        return juce::String{};
    PCREDENTIALW credential = nullptr;
    if (!CredReadW(credentialName(provider).c_str(), CRED_TYPE_GENERIC, 0, &credential))
    {
        if (GetLastError() == ERROR_NOT_FOUND) return juce::String{};
        return std::nullopt;
    }
    const auto result = juce::String::fromUTF8(reinterpret_cast<const char*>(credential->CredentialBlob),
                                                static_cast<int>(credential->CredentialBlobSize));
    CredFree(credential);
    return result;
#else
    juce::ignoreUnused(provider);
    return {};
#endif
}

juce::String readKey(Provider provider) { return readStoredKey(provider).value_or(juce::String{}); }

bool saveKey(Provider provider, const juce::String& key)
{
#if JUCE_WINDOWS
    if (!usesApiKey(provider) || (key.isNotEmpty() && !validKey(key)))
        return false;
    auto name = credentialName(provider);
    if (key.isEmpty())
        return CredDeleteW(name.c_str(), CRED_TYPE_GENERIC, 0) || GetLastError() == ERROR_NOT_FOUND;
    juce::MemoryBlock secret(key.toRawUTF8(), key.getNumBytesAsUTF8());
    CREDENTIALW credential {};
    credential.Type = CRED_TYPE_GENERIC;
    credential.TargetName = name.data();
    credential.CredentialBlobSize = static_cast<DWORD>(secret.getSize());
    credential.CredentialBlob = static_cast<LPBYTE>(secret.getData());
    credential.Persist = CRED_PERSIST_LOCAL_MACHINE;
    const auto written = CredWriteW(&credential, 0) != FALSE;
    SecureZeroMemory(secret.getData(), secret.getSize());
    return written;
#else
    juce::ignoreUnused(provider, key);
    return false;
#endif
}

static void runRequest(std::function<Reply()> work, std::function<void(Reply)> finished)
{
    const auto callback = std::make_shared<std::function<void(Reply)>>(std::move(finished));
    const auto deliver = [callback](Reply reply) {
        juce::MessageManager::callAsync([callback, reply = std::move(reply)]() mutable { (*callback)(std::move(reply)); });
    };
    if (!juce::Thread::launch([work = std::move(work), deliver] {
        try { deliver(work()); }
        catch (const std::exception&) { deliver({{}, "Could not complete the AI request."}); }
    })) deliver({{}, "Could not start the AI request."});
}

void request(const Settings& settings, juce::String key, juce::String prompt, std::function<void(Reply)> finished, bool test)
{
    runRequest([settings, key = std::move(key), prompt = std::move(prompt), test] {
        return send(settings, key, prompt, test ? RequestKind::test : RequestKind::edit);
    }, std::move(finished));
}

void requestArrangement(const Settings& settings, juce::String key, std::shared_ptr<const Arrangement> project,
                        juce::String direction, ConversationHistory previous, std::function<void(Reply)> finished)
{
    runRequest([settings, key = std::move(key), project = std::move(project), direction = std::move(direction),
                previous = std::move(previous)]() -> Reply {
        const auto prompt = arrangementPrompt(*project, direction, previous);
        if (prompt.isEmpty())
            return {{}, "Arrange needs audio or MIDI on an unlocked, unfrozen track with an empty mixer gain lane."};
        if (prompt.getNumBytesAsUTF8() > 256 * 1024)
            return {{}, "This project has too many track and clip details for a single command."};
        return send(settings, key, prompt, RequestKind::arrange);
    }, std::move(finished));
}

#if defined(UDAW_ENABLE_TESTS)
bool testResponseHandling()
{
    if (juce::SystemStats::getEnvironmentVariable("UDAW_TEST_CODEX_CLI", {}) == "1")
    {
        Settings settings;
        settings.provider = Provider::codexCli;
        const auto probe = sendCodexCli(settings, "Reply with the single word OK.", true);
        if (probe.text != "OK")
        {
            std::fprintf(stderr, "%s\n", probe.error.toRawUTF8());
            return false;
        }
    }
    for (const auto kind : {RequestKind::edit, RequestKind::arrange})
    {
        const auto prompt = juce::String::repeatedString("reference ", 450) +
            "\n" R"({"pluginCatalog":["compressor"],"tracks":["bass"],"recentConversation":["old"],"request":"quiet"})";
        auto body = object({});
        addCacheBoundary(body, "gpt-5.4", prompt, kind);
        if (body.getDynamicObject()->hasProperty("prompt_cache_options")) return false;
        addCacheBoundary(body, "gpt-6.3-astra", prompt, kind);
        if (field(field(body, "prompt_cache_options"), "mode").toString() != "explicit") return false;
        const auto input = field(body, "input");
        if (!input.isArray() || input.size() != 1) return false;
        const auto blocks = field(input[0], "content");
        if (!blocks.isArray() || blocks.size() != 2) return false;
        const auto prefix = field(blocks[0], "text").toString(), tail = field(blocks[1], "text").toString();
        if (!field(blocks[0], "prompt_cache_breakpoint").isObject() || !field(blocks[1], "prompt_cache_breakpoint").isVoid() ||
            !prefix.contains("compressor") || prefix.contains("quiet") || prefix.contains("old") ||
            !tail.contains("quiet") || !tail.contains("old") || prefix.contains("bass") != (kind == RequestKind::arrange) ||
            tail.contains("bass") != (kind == RequestKind::edit)) return false;
    }
    juce::StringPairArray headers;
    headers.set("retry-after", " 37 ");
    if (outputLimit(Provider::openai, RequestKind::arrange) != 4096 ||
        outputLimit(Provider::openai, RequestKind::edit) != 16000 ||
        !limitMessage({}, headers).contains("37") ||
        limitMessage(R"({"error":{"type":"insufficient_quota","code":"credit_balance_exhausted"}})", headers)
            != studio::tr("API credits exhausted. Check billing.") ||
        limitMessage(R"({"error":{"code":"project_spend_limit_exceeded"}})", headers).contains("37") ||
        limitMessage(R"({"error":{"code":"insufficient_quota"}})", headers).contains("37"))
        return false;
    headers.set("Retry-After", "-1");
    if (limitMessage(R"({"error":{"code":"rate_limit_exceeded"}})", headers)
            != studio::tr("API rate limit. Wait before retrying or check model limits.") ||
        limitMessage("private details", headers) != studio::tr("HTTP 429. Check API rate limits and billing."))
        return false;
    const auto error = [](Provider provider, const char* json) { return decodeReply(provider, juce::JSON::parse(json)).error; };
    const auto truncated = error(Provider::claude, R"({"stop_reason":"max_tokens","content":[{"type":"text","text":"partial"}]})");
    const auto declined = error(Provider::claude, R"({"stop_reason":"refusal"})");
    return truncated.isNotEmpty() && declined.isNotEmpty() && truncated != declined &&
           error(Provider::gemini, R"({"candidates":[{"finishReason":"MAX_TOKENS"}]})") == truncated &&
           error(Provider::gemini, R"({"promptFeedback":{"blockReason":"SAFETY"}})") == declined &&
           error(Provider::openai, R"({"status":"incomplete","incomplete_details":{"reason":"max_output_tokens"}})") == truncated &&
           error(Provider::grok, R"({"status":"completed","output":[{"type":"message","content":[{"type":"refusal"}]}]})") == declined &&
           decodeReply(Provider::claude, juce::JSON::parse(R"({"stop_reason":"end_turn","content":[{"type":"text","text":"OK"}]})")).text == "OK";
}
#endif

}
