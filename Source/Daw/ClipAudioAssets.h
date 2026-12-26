#pragma once

#include "Session.h"

namespace studio
{
template<typename Visitor>
void visitClipAudioAssets(const Clip& clip, const Visitor& visit)
{
    visit(clip.source);
    if (clip.hasProcessHistory()) visit(clip.processHistory->original);
    if (clip.offlineFx)
    {
        visit(clip.offlineFx->dry.source);
        if (clip.offlineFx->dry.hasProcessHistory()) visit(clip.offlineFx->dry.processHistory->original);
        if (clip.offlineFx->beforeEdit) visit(clip.offlineFx->beforeEdit);
    }
    if (clip.compound)
        for (const auto& event : clip.compound->events)
            visitClipAudioAssets(event, visit);
}
}
