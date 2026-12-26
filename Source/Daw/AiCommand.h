#pragma once

#include "AiSettings.h"
#include "AiEditorActions.h"
#include "Session.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <deque>

namespace ai
{
struct ApiTrace
{
    juce::String request, response;
    int httpStatus = 0;
};

struct Reply
{
    juce::String text, error;
    std::optional<ApiTrace> trace;
};

struct Selection
{
    int track = -1, midiClip = -1;
    bool master = false;
    std::vector<int> clips;
};

struct EditorContext
{
    Selection selection;
    double playhead = 0.0;
    size_t clipboardTracks = 0;
    uint64_t clipboardRevision = 0;
};

struct Plan
{
    ProjectEdits edits;
    juce::String summary;
    std::optional<EditorAction> editorAction;
    uint64_t clipboardRevision = 0;
    bool rejected = false;
    bool canApply() const { return edits.hasActions() || editorAction.has_value(); }
};

enum class ConversationOutcome { replied, applied, failed, canceled };

struct ConversationTurn
{
    juce::String request, response;
    ConversationOutcome outcome;
};

class ConversationHistory
{
public:
    static constexpr size_t maxTurns = 60;
    void add(const juce::String& request, const juce::String& response, ConversationOutcome);
    void clear() { turns.clear(); }
    const std::deque<ConversationTurn>& messages() const { return turns; }
    juce::var context() const;
    bool save(const juce::File& directory, const juce::File& project) const;
    void load(const juce::File& directory, const juce::File& project);

private:
    std::deque<ConversationTurn> turns;
};

juce::String selectionText(const Arrangement&, const Selection&);
juce::String projectPrompt(const Arrangement&, const Selection&, const juce::String& command,
                            const ConversationHistory& previous = {},
                            const juce::Array<juce::PluginDescription>& enabledPlugins = {},
                            const EditorContext& = {});
Plan preview(const Arrangement&, juce::String response,
             const juce::Array<juce::PluginDescription>& enabledPlugins = {}, double sampleRate = 48000,
             const EditorContext& = {});
Plan newProjectPlan(const Arrangement&, juce::String name);
juce::String arrangementPrompt(const Arrangement&, const juce::String& direction, const ConversationHistory& previous = {});
Plan previewArrangement(const Arrangement&, juce::String response);
void request(const Settings&, juce::String key, juce::String prompt, std::function<void(Reply)> finished, bool connectionTest = false);
void requestArrangement(const Settings&, juce::String key, std::shared_ptr<const Arrangement>, juce::String direction,
                        ConversationHistory previous, std::function<void(Reply)> finished);
int runTests();
bool testResponseHandling();
}
