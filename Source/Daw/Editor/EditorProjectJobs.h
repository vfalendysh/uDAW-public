#pragma once

#include "Editor.h"
#include "../DawProject.h"

namespace studio::app
{
struct Editor::ProjectCopy
{
    juce::File source, destination;
    ProjectView view;
    std::unique_ptr<ProjectSavePreparation> prepared;
    std::function<void(const juce::String&)> complete;
    std::function<bool()> archiveDestinationUnchanged;
    CaptureCheck captureError;
    bool archive = false, historyTrimmed = false;
    juce::String write(const std::atomic<bool>& cancelled, std::atomic<ExportPhase>& phase);
};

struct Editor::ExportJob
{
    std::unique_ptr<Session::FreezeRequest> freeze;
    Session::ExportRequest request;
    std::optional<Session::RenderQueueRequest> queue;
    std::optional<dawProject::Export> exchange;
    std::unique_ptr<ProjectCopy> projectCopy;
    juce::File exchangePath;
    juce::StringArray exchangeWarnings;
    std::atomic<bool> cancelled {false}, ready {false};
    std::atomic<double> progress {0};
    std::atomic<ExportPhase> phase {ExportPhase::rendering};
    juce::String error;
};

struct Editor::ProjectOpenJob
{
    struct Progress { ProjectLoadPhase phase; float fraction; };
    juce::File file;
    PreparedProject prepared;
    juce::String error;
    std::atomic<Progress> progress {{ProjectLoadPhase::manifest, -1}};
    std::atomic<bool> cancelled {false}, ready {false};
    bool startup = false, skipPlugins = false, creatingPlugins = false;
    ProjectLoadingView* splash = nullptr;
    ReplacementState opening {};
    std::optional<ExchangeOpening> exchange;
    std::function<void()> finished;
};

struct Editor::RecoverySaveJob
{
    juce::File file, target;
    ProjectView view;
    std::unique_ptr<ProjectSavePreparation> prepared;
    std::array<uint64_t, 4> key;
    juce::String error;
    std::atomic<bool> ready {false};
    bool discard = false, superseded = false, immediate = false;
    std::shared_ptr<juce::InterProcessLock> claim;
};
}
