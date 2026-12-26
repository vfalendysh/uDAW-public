#pragma once

#include "ProjectExchange.h"
#include "SoundToolViews.h"

namespace studio
{
class ExchangeReviewView final : public SoundToolView
{
public:
    ExchangeReviewView(const juce::File&, projectExchange::Format, const PreparedProject&);
    void focusCancel();

private:
    juce::Label source, summary;
    SettingsTextEditor report;
};
}
