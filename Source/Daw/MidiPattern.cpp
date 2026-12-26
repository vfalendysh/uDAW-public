#include "MidiPattern.h"
#include <algorithm>
#include <cstring>
#include <utility>

bool MidiControl::accepts(const juce::MidiMessage& event)
{
    return event.isController() || event.isPitchWheel() || event.isProgramChange();
}

MidiControl MidiControl::fromMessage(const juce::MidiMessage& event, double at)
{
    jassert(accepts(event));
    const auto* data = event.getRawData();
    // Projects keep the fixed four-field control tuple. Program Change has one data byte on the wire.
    return {at, data[0], data[1], event.isProgramChange() ? 0 : data[2]};
}

juce::MidiMessage MidiControl::message(double timestamp) const
{
    if (isProgramChange())
        return juce::MidiMessage::programChange((status & 0xf) + 1, first).withTimeStamp(timestamp);
    return juce::MidiMessage(status, first, second, timestamp);
}

MidiControllerChase::Record::Record(const juce::MidiMessage& message)
{
    juce::MidiBuffer buffer;
    buffer.addEvent(message, 0);
    bytes.assign(buffer.data.begin(), buffer.data.end());
    payload = static_cast<size_t>((*buffer.begin()).data - buffer.data.begin());
}

MidiControllerChase::MidiControllerChase() : latest(channelCount * perChannel), overflowHistory(channelCount)
{
    parameters.reserve(parameterCapacity);
    for (auto& channel : overflowHistory)
        channel.recent.reserve(channelHistory);
    pending.reserve(latest.size());
    result.reserve(parameterCapacity + latest.size() + 2 * channelCount);
    batch.reserve(maxBufferBytes());
}

void MidiControllerChase::clear()
{
    std::fill(latest.begin(), latest.end(), Event{});
    parameters.clear();
    if (std::exchange(parameterOverflow, false))
        for (auto& channel : overflowHistory)
        {
            channel.recent.clear();
            channel.prefix = {};
        }
    result.clear();
    nextOrder = 0;
    clearProgramBanks();
}

bool MidiControllerChase::earlier(const Event& left, const Event& right)
{
    return std::pair{left.control.beat, left.order} < std::pair{right.control.beat, right.order};
}

void MidiControllerChase::addOverflowParameter(Event event)
{
    auto& [recent, prefix] = overflowHistory[event.control.status & 0x0f];
    // Keep the oldest retained event at the front. The remaining messages are sorted once at collection.
    const auto newer = [](const auto& left, const auto& right) { return earlier(right, left); };
    if (recent.size() < channelHistory)
    {
        recent.push_back(event);
        std::push_heap(recent.begin(), recent.end(), newer);
        return;
    }
    if (earlier(recent.front(), event))
    {
        std::pop_heap(recent.begin(), recent.end(), newer);
        std::swap(recent.back(), event);
        std::push_heap(recent.begin(), recent.end(), newer);
    }
    const auto controller = event.control.first;
    // The retained tail may begin with Data Entry, so retain the selector state at its boundary.
    if (controller == 121 || (controller >= 98 && controller <= 101))
    {
        auto& prior = prefix[controller == 121 ? prefixCount - 1 : static_cast<size_t>(controller - 98)];
        if (prior.order == 0 || earlier(prior, event))
            prior = event;
    }
}

void MidiControllerChase::rememberProgramBank(MidiControl control)
{
    auto& bank = programBanks[control.status & 0xf][control.first == 32];
    const Event event{control, ++nextOrder};
    if (bank.order == 0 || earlier(bank, event)) bank = event;
}

void MidiControllerChase::add(MidiControl control)
{
    const auto pitch = (control.status & 0xf0) == 0xe0;
    const size_t channel = control.status & 0x0f;
    const auto controller = control.isProgramChange() ? programChange : pitch ? pitchWheel : static_cast<size_t>(control.first);
    if (controller == 120 || controller == 123) return;
    const Event event{control, ++nextOrder};
    if (controller == 6 || controller == 38 || (controller >= 96 && controller <= 101) || controller == 121)
    {
        // RPN and NRPN select a parameter before each data entry. Replaying only the latest CC per
        // address changes which parameter gets written and loses relative increments and decrements.
        if (!parameterOverflow && parameters.size() == MidiPattern::maxEvents)
        {
            // All messages fit until overlapping clips exceed a full pattern's capacity.
            // Preserve the newest writes per channel so one dense clip cannot starve the others.
            parameterOverflow = true;
            for (const auto& previous : parameters)
                addOverflowParameter(previous);
            parameters.clear();
        }
        if (parameterOverflow)
            addOverflowParameter(event);
        else
            parameters.push_back(event);
        if (controller != 121) return;
    }
    auto& current = latest[channel * perChannel + controller];
    if (current.order == 0 || control.beat >= current.control.beat)
    {
        current = event;
        if (control.isProgramChange())
            programBanks[channel] = {latest[channel * perChannel], latest[channel * perChannel + 32]};
    }
}

std::span<const MidiControl> MidiControllerChase::collect()
{
    if (parameterOverflow)
    {
        parameters.clear();
        for (const auto& [recent, prefix] : overflowHistory)
        {
            const auto& reset = prefix.back();
            for (const auto& event : prefix)
                if (event.order != 0 && !earlier(event, reset))
                    parameters.push_back(event);
            parameters.insert(parameters.end(), recent.begin(), recent.end());
        }
    }
    pending.clear();
    for (size_t i = 0; i < latest.size(); ++i)
    {
        const auto& event = latest[i];
        const auto controller = i % perChannel;
        if (event.order == 0 || controller == 121) continue;
        const auto& reset = latest[i - controller + 121];
        const auto persistent = controller == 0 || controller == 32 || controller == 7 || controller == 10 ||
            (controller > 121 && controller < pitchWheel) || controller == programChange;
        if (persistent || reset.order == 0 || earlier(reset, event))
            pending.push_back(&event);
    }

    std::sort(pending.begin(), pending.end(), [&](const auto* left, const auto* right) {
        return earlier(*left, *right);
    });
    if (!std::is_sorted(parameters.begin(), parameters.end(), earlier))
        std::sort(parameters.begin(), parameters.end(), earlier);
    result.clear();
    struct ParameterSelection
    {
        int family = 0;
        std::array<int, 2> selector {-1, -1};
        bool coarse = false, fine = false;
    };
    std::array<ParameterSelection, channelCount> selections {};
    const auto restore = [&](const MidiControl& control) {
        if ((control.status & 0xf0) == 0xb0)
        {
            auto& selection = selections[control.status & 0xf];
            const auto controller = control.first;
            if (controller == 121)
                selection = {};
            else if (controller >= 98 && controller <= 101)
            {
                const auto family = controller >= 100 ? 1 : 2;
                if (family != selection.family)
                {
                    selection = {};
                    selection.family = family;
                }
                auto& selector = selection.selector[controller & 1];
                if (selector != control.second)
                {
                    selector = control.second;
                    selection.coarse = selection.fine = false;
                }
            }
            else if (controller == 6)
            {
                const auto [lsb, msb] = selection.selector;
                selection.coarse = lsb >= 0 && msb >= 0 && (lsb != 127 || msb != 127);
                selection.fine = false;
            }
            else if (controller == 38)
                selection.fine = selection.coarse;
            else if ((controller == 96 || controller == 97) && !selection.fine)
                return; // Relative writes are only repeatable after a complete absolute value in this selection.
        }
        result.push_back(control);
    };
    auto parameter = parameters.begin();
    for (const auto* control : pending)
    {
        while (parameter != parameters.end() && earlier(*parameter, *control))
            restore((parameter++)->control);
        if (control->control.isProgramChange())
        {
            const auto channel = static_cast<size_t>(control->control.status & 0xf);
            for (const auto& bank : programBanks[channel])
            {
                if (bank.order == 0) continue;
                const auto& pendingBank = latest[channel * perChannel + bank.control.first];
                if (earlier(*control, pendingBank)) restore(bank.control);
            }
        }
        restore(control->control);
    }
    while (parameter != parameters.end())
        restore((parameter++)->control);
    return result;
}

void MidiControllerChase::prependTo(juce::MidiBuffer& events)
{
    const auto controls = collect();
    if (controls.empty()) return;
    // Adding thousands of sample-zero events through addEvent repeatedly scans the buffer.
    // Copy the record produced by JUCE itself so playback does not depend on a fixed header layout.
    batch.resize(controls.size() * controlRecord.bytes.size());
    auto* record = batch.data();
    for (const auto& control : controls)
    {
        const auto& source = control.isProgramChange() ? programRecord : controlRecord;
        std::memcpy(record, source.bytes.data(), source.bytes.size());
        auto* message = record + source.payload;
        message[0] = static_cast<juce::uint8>(control.status);
        message[1] = static_cast<juce::uint8>(control.first);
        if (!control.isProgramChange()) message[2] = static_cast<juce::uint8>(control.second);
        record += source.bytes.size();
    }
    events.data.insertArray(0, batch.data(), static_cast<int>(record - batch.data()));
}

std::optional<MidiClip> sliceMidiClip(const MidiClip& clip, double begin, double end, double destination, bool retainId,
                                     bool expandRepeats)
{
    constexpr double sectionEpsilon = 1.0e-8;
    auto segment = clip;
    if (!retainId)
        segment.id = juce::Uuid();
    segment.beat = destination;
    if (segment.compSource) segment.compSource->offset += begin - clip.beat;
    segment.length = end - begin;
    if (!expandRepeats && std::abs(begin - clip.beat) <= sectionEpsilon && std::abs(end - clip.end()) <= sectionEpsilon)
        return segment;
    segment.drummer.reset();
    segment.band.reset();
    segment.steps.reset();
    segment.patternLink = juce::Uuid::null();
    segment.chanceRepeatOffset = 0;

    auto pattern = std::make_shared<MidiPattern>();
    pattern->beats = segment.length;
    const auto& original = *clip.pattern;
    const auto first = std::max(0, static_cast<int>(std::floor((begin - clip.beat) / original.beats)) - 1);
    std::vector<MidiControl> controlsAtStart;
    if (first > 0)
    {
        // A program early in the previous repeat can use a bank selected near the end of the repeat before it.
        for (auto control : original.controls)
            if (control.isBankSelect())
            {
                control.beat += clip.beat + (first - 1) * original.beats;
                controlsAtStart.push_back(control);
            }
    }
    for (int repetition = first;; ++repetition)
    {
        const auto offset = clip.beat + repetition * original.beats;
        if (offset >= end || offset >= clip.end())
            break;
        const auto repeatEnd = std::min({offset + original.beats, clip.end(), end});
        for (const auto& note : original.notes)
        {
            if (!playsMidiNote(note, static_cast<uint32_t>(clip.chanceRepeatOffset) + repetition)) continue;
            const auto start = std::max(begin, offset + note.beat);
            const auto stop = std::min(end, offset + note.beat + note.length);
            if (stop - start + sectionEpsilon < MidiPattern::minimumLength)
                continue;
            if (pattern->notes.size() + pattern->controls.size() >= MidiPattern::maxEvents)
                return {};
            auto edited = note;
            edited.chance = 100;
            edited.chanceGroup = 0;
            edited.beat = start - begin;
            edited.length = std::max(MidiPattern::minimumLength, stop - start);
            pattern->notes.push_back(edited);
        }
        for (const auto& control : original.controls)
        {
            const auto at = offset + control.beat;
            if (at > repeatEnd || (at == repeatEnd && !control.isSustainRelease()))
                continue;
            if (at < begin)
            {
                if ((control.status & 0xf0) == 0xb0 && control.first == 64 && offset + original.beats <= begin)
                    continue;
                auto prior = control;
                prior.beat = at;
                controlsAtStart.push_back(prior);
            }
            else
            {
                auto output = control;
                output.beat = std::max(0.0, at - begin);
                if (pattern->notes.size() + pattern->controls.size() >= MidiPattern::maxEvents)
                    return {};
                pattern->controls.push_back(output);
            }
        }
        if (repeatEnd > begin)
        {
            const auto sustained = original.sustainedChannelsAt(repeatEnd - offset);
            for (size_t channel = 0; channel < sustained.size(); ++channel)
                if (sustained.test(channel))
                    pattern->controls.push_back({repeatEnd - begin, 0xb0 + static_cast<int>(channel), 64, 0});
            if (pattern->notes.size() + pattern->controls.size() > MidiPattern::maxEvents)
                return {};
        }
    }
    if (!controlsAtStart.empty())
    {
        std::stable_sort(controlsAtStart.begin(), controlsAtStart.end(),
                         [](const auto& left, const auto& right) { return left.beat < right.beat; });
        MidiControllerChase chase;
        for (const auto& control : controlsAtStart) chase.add(control);
        const auto carried = chase.collect();
        if (pattern->notes.size() + pattern->controls.size() + carried.size() > MidiPattern::maxEvents)
            return {};
        pattern->controls.insert(pattern->controls.begin(), carried.begin(), carried.end());
        for (size_t i = 0; i < carried.size(); ++i) pattern->controls[i].beat = 0;
    }
    if (!pattern->valid())
        return {};
    segment.pattern = std::move(pattern);
    return segment;
}

bool MidiPattern::valid() const
{
    if (!std::isfinite(beats) || beats < minimumLength || beats > maximumLength || notes.size() + controls.size() > maxEvents)
        return false;
    for (const auto& note : notes)
        if (!std::isfinite(note.beat) || !std::isfinite(note.length) || note.beat < 0 || note.length < minimumLength ||
            note.beat + note.length > beats + 1.e-8 || note.key < 0 || note.key > 127 ||
            note.velocity < 1 || note.velocity > 127 || note.channel < 1 || note.channel > 16 ||
            note.chance < 1 || note.chance > 100 || !juce::isPositiveAndBelow(note.chanceGroup, DrumSteps::maximumGroup + 1))
            return false;
    for (const auto& control : controls)
        if (!std::isfinite(control.beat) || control.beat < 0 || control.beat > beats ||
            (control.beat == beats && !control.isSustainRelease()) ||
            control.first < 0 || control.first > 127 || control.second < 0 || control.second > 127 ||
            (control.isProgramChange() ? control.second != 0 : (control.status & 0xf0) != 0xb0 && (control.status & 0xf0) != 0xe0) ||
            control.status < 0 || control.status > 255)
            return false;
    return true;
}

std::bitset<16> MidiPattern::sustainedChannelsAt(double end) const
{
    std::array<double, 16> lastBeat;
    lastBeat.fill(-1);
    std::bitset<16> sustained;
    for (const auto& control : controls)
        if ((control.status & 0xf0) == 0xb0 && control.first == 64 &&
            (control.beat < end || (control.beat == end && control.isSustainRelease())))
        {
            const auto channel = static_cast<size_t>(control.status & 0x0f);
            if (control.beat >= lastBeat[channel])
            {
                lastBeat[channel] = control.beat;
                sustained.set(channel, !control.isSustainRelease());
            }
        }
    return sustained;
}

MidiPattern MidiPattern::fromMessages(const juce::MidiMessageSequence& sequence, double unitsPerBeat, double minimumBeats)
{
    MidiPattern pattern;
    pattern.beats = std::max(minimumLength, minimumBeats);
    // Keep one extra represented event so validation can reject an oversized sequence.
    for (int i = 0; i < sequence.getNumEvents() && pattern.notes.size() + pattern.controls.size() <= maxEvents; ++i)
    {
        const auto* event = sequence.getEventPointer(i);
        const auto& message = event->message;
        const auto beat = std::max(0.0, message.getTimeStamp() / unitsPerBeat);
        if (message.isNoteOn())
        {
            const auto end = event->noteOffObject != nullptr ? event->noteOffObject->message.getTimeStamp() / unitsPerBeat
                                                            : std::max(minimumBeats, beat + 0.25);
            const auto length = std::max(minimumLength, end - beat);
            pattern.notes.push_back({beat, length, message.getNoteNumber(), message.getVelocity(), message.getChannel()});
            pattern.beats = std::max(pattern.beats, beat + length);
        }
        else if (MidiControl::accepts(message))
        {
            const auto control = MidiControl::fromMessage(message, beat);
            pattern.controls.push_back(control);
            if (!control.isSustainRelease() || beat != minimumBeats)
                pattern.beats = std::max(pattern.beats, beat + minimumLength);
        }
    }
    return pattern;
}

void MidiPattern::addMessages(juce::MidiMessageSequence& output, const std::function<double(double)>& tickAt, double totalBeats,
                              const PlaceNote& placeNote, int chanceRepeatOffset) const
{
    const EmitNote emit = [&](OutputNote placed) {
        if (placed.off <= placed.on || !juce::isPositiveAndBelow(placed.key, 128))
            return;
        auto on = juce::MidiMessage::noteOn(placed.channel, placed.key, static_cast<juce::uint8>(placed.velocity));
        auto off = juce::MidiMessage::noteOff(placed.channel, placed.key);
        on.setTimeStamp(tickAt(placed.on));
        off.setTimeStamp(tickAt(placed.off));
        // A clipped note can have positive length but round to a single tick position.
        const auto onTick = juce::roundToInt(on.getTimeStamp());
        if (juce::roundToInt(off.getTimeStamp()) <= onTick)
            off.setTimeStamp(onTick + 1);
        output.addEvent(on);
        output.addEvent(off);
    };
    for (int repeat = 0; repeat * beats < totalBeats; ++repeat)
    {
        const auto start = repeat * beats;
        const auto end = std::min(beats, totalBeats - start);
        for (const auto& note : notes)
        {
            if (note.beat >= end || !playsMidiNote(note, static_cast<uint32_t>(chanceRepeatOffset) + repeat))
                continue;
            const auto onBeat = start + note.beat;
            const auto offBeat = start + std::min(end, note.beat + note.length);
            if (placeNote) placeNote(note, onBeat, offBeat, start + end, emit);
            else emit({note.channel, note.key, note.velocity, onBeat, offBeat});
        }
        for (const auto& control : controls)
            if (control.beat < end || (control.beat == end && control.isSustainRelease()))
                output.addEvent(control.message(tickAt(start + control.beat)));
        const auto sustainChannels = sustainedChannelsAt(end);
        for (size_t channel = 0; channel < sustainChannels.size(); ++channel)
            if (sustainChannels.test(channel))
                output.addEvent(juce::MidiMessage::controllerEvent(static_cast<int>(channel) + 1, 64, 0),
                                tickAt(start + end));
    }
}
