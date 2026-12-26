#pragma once

enum class TrackBadge
{
    // Keep the stored IDs stable. The picker defines its own display order.
    initial, acousticGuitar, bassGuitar, piano, microphone, drums, synth, strings,
    brass, flute, headphones, speaker, waveform, sample, percussion, effects,
    electricGuitar, uprightBass, saxophone, harmonica, organ, accordion, tambourine,
    drumMachine, amplifier, loop, performance, ukulele, banjo, clarinet, harp, marimba,
    triangle, bell, turntable, midi,
    count
};
