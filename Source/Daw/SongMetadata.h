#pragma once

#include <juce_core/juce_core.h>
#include <array>
#include "../Shared/Dsp/MusicalKey.h"

enum class SongField { title, artist, album, year, track, genre, version, comments };

struct SongMetadata
{
    // Editing hints are project-only, never audio export tags.
    MusicalKey projectKey;
    bool detectKey = false;

    struct Field { const char* key; const char* label; int length; };
    static constexpr std::array fields {
        Field{"title", "Song title", 160}, Field{"artist", "Artist / author", 160},
        Field{"album", "Album", 160}, Field{"year", "Year", 4}, Field{"track", "Track number", 4},
        Field{"genre", "Genre", 80}, Field{"version", "Version", 80}, Field{"comments", "Comments", 1024}
    };

    const juce::String& operator[](SongField field) const { return values[static_cast<size_t>(field)]; }
    bool operator==(const SongMetadata&) const = default;

    void set(SongField field, juce::String text)
    {
        const auto index = static_cast<size_t>(field);
        if (field == SongField::year || field == SongField::track)
            text = text.retainCharacters("0123456789");
        else if (field != SongField::comments)
            text = text.replaceCharacters("\r\n\t", "   ");
        values[index] = text.trim().substring(0, fields[index].length);
    }

private:
    std::array<juce::String, fields.size()> values;
};
