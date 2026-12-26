#pragma once

#include "StudioFixtures.h"
#include "../../Session.h"

namespace studio_tests
{
bool loopLayersUseGroupEffects();
bool applicationInputNeedsPrintedAudio();
int exerciseMonitorRouting();
int exerciseInternalRecording();
int exerciseHardwareInsert();
bool captureTake(Session& session, int track, float backingLevel);
bool renderMatches(Session& session);
bool graphicEqShapesOutput();
enum class MonitorTransport { stopped, playback, recording };
bool monitorMatchesClip(MonitorTransport transport);
bool masterSpectrumReadsStereo();
bool liveLoudnessMeasuresStereoWindows();
bool trackSpectrumReadsOnlyItsChannel();
bool phaseScopeFollowsProjectTime();
bool synthFollowsTempo();
}
