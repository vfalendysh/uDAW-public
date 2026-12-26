#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>
namespace studio::helix13
{
constexpr double tau = 6.283185307179586;
enum
{
    Hold,
    Timing,
    Phase,
    Wave,
    Pluck,
    Cutoff,
    Motion,
    Attack,
    Decay,
    Sustain,
    Release,
    Echo,
    Space,
    Gain,
    Dist,
    Mod,
    Filter,
    Pitch,
    Lock,
    Steps = Lock + 4,
    LegacyCount = Steps + 13,
    LfoRate = LegacyCount,
    LfoShape,
    DelayDivision,
    Feedback,
    RoomDecay,
    Spread,
    Count
};
using Params = std::array<double, Count>;
constexpr const char *labels[] = {"Glyph hold", "Clock",       "Start glyph", "Wave",        "Pluck",   "Cutoff",
                                  "LFO",        "Attack",      "Decay",       "Sustain",     "Release", "Delay",
                                  "Room",       "Level",       "Drive",       "Motion",      "Filter",  "Harmony",
                                  "Drive lock", "Motion lock", "Filter lock", "Harmony lock"};
constexpr const char *names[][5] = {{"Saturate", "Tube", "Fold", "Crush", "Fuzz"},
                                    {"Phaser", "Chorus", "Flanger", "Vibrato", "Tremolo"},
                                    {"High pass", "Low pass", "Formant", "Band pass", "Comb"},
                                    {"Octave", "Fifth", "Drift", "Drop", "Ring"}};
constexpr int contour[] = {0, 0, 0, 2, 4, 5, 7, 9, 2, -2, -3, -5, -12};
inline Params defaults()
{
    Params p = {1,   0,   6. / 19, .38, .46, .57, .23, .06, .44, .38, .32,
                .26, .23, .57,     .32, .32, .54, .26, 0,   0,   .5,  1. / 6};
    for (int i = 0; i < 13; i++)
        p[Steps + i] = (12 + contour[i]) / 24.;
    // Keep the original coefficients at exactly representable midpoints.
    p[LfoRate] = p[Feedback] = p[RoomDecay] = p[Spread] = .5;
    p[DelayDivision] = 2. / 3;
    return p;
}
inline int quant(int i)
{
    if (i >= LegacyCount) return i == LfoShape || i == DelayDivision ? 3 : 0;
    return i == Timing || i == Hold ? 1 : i == Phase ? 19 : i >= Steps ? 24 : i >= Lock ? 6 : 0;
}
inline int rounded(double x)
{
    return int(std::lround(x));
}
inline double norm(int i, double x)
{
    x = std::isfinite(x) ? std::clamp(x, 0., 1.) : 0.;
    int n = quant(i);
    return n ? rounded(n * x) / double(n) : x;
}
inline int duration(const Params &p)
{
    return p[Hold] > .5 ? 3 : 1;
}
inline int step(int n)
{
    return n % 13;
}
inline int glyph(const Params &p, int n)
{
    return (rounded(19 * p[Phase]) + n / duration(p)) % 20;
}
inline int effect(const Params &p, int g, int lane)
{
    int lock = rounded(6 * p[Lock + lane]); // 0 auto, 1..5 fixed, 6 bypass
    return lock ? lock - 1 : ((g + 20 - lane) % 20) / 4;
}
inline double freq(double key)
{
    return 440 * std::exp2((key - 69) / 12);
}
inline double seconds(int i, double x)
{
    return .003 + x * x * (i == Attack ? .75 : i == Release ? 2.4 : 1.5);
}
inline double hz(double x)
{
    return 90 * std::exp2(7 * x);
}
inline double sat(double x)
{
    return x / (1 + std::abs(x));
}
inline double lerp(double x, double y, double t)
{
    return x + (y - x) * t;
}
inline double lfoHz(double amount) { return .43 * std::exp2(8 * (amount - .5)); }
inline double feedbackGain(double amount) { return .78 * amount; }
inline double roomGain(double amount) { return .77 + .34 * (amount - .5); }
inline double lfoSignal(double phase, int shape)
{
    switch (shape)
    {
        case 1: return 1 - 4 * std::abs(phase - .5);
        case 2: return phase < .5 ? 1 : -1;
        case 3: return 2 * phase - 1;
        default: return std::sin(tau * phase);
    }
}

struct Modulation
{
    Modulation(const Params& p, double sr, double bpm)
        : increment(lfoHz(p[LfoRate]) / sr), shape(rounded(3 * p[LfoShape])),
          delay(sr * (15 * (1 + rounded(3 * p[DelayDivision]))) / std::clamp(bpm, 30., 300.)),
          feedback(feedbackGain(p[Feedback])), decay(roomGain(p[RoomDecay])), spread(2 * p[Spread]) {}

    double increment;
    int shape;
    double delay, feedback, decay, spread;
};

struct DelayLine
{
    std::vector<float> data;
    int at = 0;
    void init(int n)
    {
        data.assign(n + 4, 0);
        at = 0;
    }
    double tap(double d) const
    {
        double i = at - std::clamp(d, 1., double(data.size() - 2));
        if (i < 0)
            i += data.size();
        int k = int(i);
        return lerp(data[k], data[(k + 1) % data.size()], i - k);
    }
    void push(double x)
    {
        data[at] = float(x);
        if (++at == int(data.size()))
            at = 0;
    }
    void clear()
    {
        std::fill(data.begin(), data.end(), 0.f);
        at = 0;
    }
};
struct Voice
{
    int key = -1, id = -1, ch = 0, stage = 0, fx[4] = {};
    std::uint64_t age = 0;
    double delta = 0, phase = 0, sub = 0, vel = 0, env = 0, pan = 0, lp = 0, mid = 0, vowel = 0, ap = 0, ap2 = 0,
           dc = 0;
    double mul = 2, damp = 0;
    DelayLine string, mod;
    int written = 0;
    void init(double sr)
    {
        // MIDI key zero with the contour one octave down is the longest period.
        const auto longestPeriod = sr / freq(-12);
        string.init(int(std::ceil(longestPeriod)));
        mod.init(int(std::ceil(std::max(.04 * sr, .72 * longestPeriod))));
        key = -1;
    }
    void start(const Params &p, int n, int k, int noteId, int channel, double v, double sr)
    {
        key = k;
        id = noteId;
        ch = channel;
        vel = v;
        stage = 0;
        age = 0;
        written = 0;
        phase = sub = env = lp = mid = vowel = ap = ap2 = dc = damp = 0;
        for (int i = 0; i < 4; i++)
            fx[i] = effect(p, glyph(p, n), i);
        delta = std::clamp(freq(k + rounded(p[Steps + step(n)] * 24) - 12) / sr, freq(-12) / sr, .2);
        mul = fx[3] == 1 ? 1.5 : fx[3] == 2 ? 1.007 : fx[3] == 3 ? .5 : fx[3] == 4 ? 2.71 : 2;
        pan = .23 * std::sin(n * 2.399 + k);
    }
    double tick(const Params &p, double sr, double lfo, double a, double d, double r, double tone)
    {
        ++age;
        if (stage == 0)
        {
            env += a;
            if (env >= 1)
            {
                stage = 1;
                env = 1;
            }
        }
        else if (stage == 1)
            env += (p[Sustain] - env) * d;
        else if ((env *= r) < .00005)
        {
            key = -1;
            return 0;
        }
        phase += delta;
        phase -= std::floor(phase);
        sub += delta * mul;
        sub -= std::floor(sub);
        double sine = std::sin(tau * phase), tri = 1 - 4 * std::abs(phase - .5);
        double x = p[Wave] < .5 ? lerp(sine, -tri, 2 * p[Wave]) : lerp(-tri, std::tanh(3 * sine), 2 * p[Wave] - 1);
        double harmony = std::sin(tau * sub);
        if (fx[3] != 5)
            x = lerp(x, fx[3] == 4 ? x * harmony : harmony, p[Pitch] * .68);
        // Fractional tuned delay, progressively damped excitation
        double period = 1 / delta;
        double back = written > period + 1 ? string.tap(period) : 0;
        damp += .64 * (back - damp);
        string.push(x * std::max(0., 1 - age / (2.5 * period)) + .975 * damp);
        x = lerp(x, .26 * x + .92 * back, p[Pluck]);
        lp += tone * (x - lp);
        x = lp;
        int f = fx[0];
        double hot = x * (1 + 8 * p[Dist]);
        if (f != 5)
            x = lerp(x,
                     f == 0   ? std::tanh(hot)
                     : f == 1 ? std::tanh(hot + .35) - .336
                     : f == 2 ? std::sin(hot)
                     : f == 3 ? std::round(x * 12) / 12
                              : std::tanh(hot * 4),
                     p[Dist]);
        mod.push(x);
        written = std::min(written + 1, int(sr));
        auto tap = [&](double t) { return written > t + 2 ? mod.tap(t) : 0.; };
        f = fx[1];
        double y = x;
        if (f == 0)
        {
            double b = .68 + .24 * lfo;
            double z = ap - b * x;
            ap = x + b * z;
            y = ap2 - b * z;
            ap2 = z + b * y;
        }
        if (f == 1)
            y = tap(sr * (.016 + .003 * lfo));
        if (f == 2)
            y = tap(sr * (.002 + .0018 * lfo));
        if (f == 3)
            y = tap(sr * (.005 + .001 * lfo));
        if (f == 4)
            y = x * (.5 + .5 * lfo);
        x = lerp(x, y, p[Mod]);
        mid += std::min(1., tau * (950 + 420 * lfo) / sr) * (x - mid);
        vowel += std::min(1., tau * 260 / sr) * (mid - vowel);
        f = fx[2];
        y = x;
        if (f == 0)
            y = x - mid;
        if (f == 1)
            y = mid;
        if (f == 2)
            y = 1.9 * (mid - vowel) + .23 * (x - mid);
        if (f == 3)
            y = mid - vowel;
        if (f == 4)
            y = .65 * (x + tap(period * .72));
        x = lerp(x, y, p[Filter]);
        dc += .002 * (x - dc);
        return (x - dc) * vel * env;
    }
};
struct Engine
{
    Params p = defaults();
    std::array<Voice, 10> voices;
    DelayLine dl, dr, room[4];
    double sr = 48000, lfo = 0, bpm = 120, level = 0, delayTime = 0;
    int next = 0, last = 0;
    void init(double rate)
    {
        sr = rate;
        for (auto &v : voices)
            v.init(sr);
        dl.init(int(sr * 2));
        dr.init(int(sr * 2));
        for (auto &t : room)
            t.init(int(sr * .09));
        reset();
    }
    void reset()
    {
        for (auto &v : voices)
            v.key = -1;
        next = last = 0;
        lfo = 0;
        clearTails();
    }
    void clearTails()
    {
        level = delayTime = 0;
        dl.clear();
        dr.clear();
        for (auto &t : room)
            t.clear();
    }
    void trigger(int n, int key, double velocity, int id = -1, int ch = 0)
    {
        last = n % (260 * duration(p));
        Voice *dest = &voices[0];
        for (auto &v : voices)
        {
            if (v.key < 0)
            {
                dest = &v;
                break;
            }
            if (v.env < dest->env)
                dest = &v;
        }
        dest->start(p, last, key, id, ch, std::clamp(velocity, 0., 1.), sr);
    }
    void off(int k, int id, int ch)
    {
        for (auto &v : voices)
            if (v.key == k && v.ch == ch && (id < 0 || v.id == id))
                v.stage = 2;
    }
    void releaseAll()
    {
        for (auto &v : voices)
            v.stage = 2;
    }
    void releaseChannel(int channel)
    {
        for (auto &voice : voices)
            if (voice.key >= 0 && voice.ch == channel)
                voice.stage = 2;
    }
    void silenceChannel(int channel)
    {
        for (auto &voice : voices)
            if (voice.key >= 0 && voice.ch == channel)
                voice.key = -1;
        if (std::none_of(voices.begin(), voices.end(), [](const Voice &voice) { return voice.key >= 0; }))
            clearTails();
    }
    std::array<float, 2> tick(const Modulation& settings)
    {
        lfo += settings.increment;
        if (lfo >= 1)
            lfo -= 1;
        double m = lfoSignal(lfo, settings.shape);
        double tone = 1 - std::exp(-tau * hz(p[Cutoff]) * std::exp2(m * 2 * p[Motion]) / sr);
        double a = 1 / (sr * seconds(Attack, p[Attack])), d = std::min(1., 5 / (sr * seconds(Decay, p[Decay]))),
               r = std::exp(-8 / (sr * seconds(Release, p[Release])));
        double l = 0, h = 0;
        for (auto &v : voices)
            if (v.key >= 0)
            {
                double x = v.tick(p, sr, m, a, d, r, tone);
                const auto pan = v.pan * settings.spread;
                l += x * (1 - pan);
                h += x * (1 + pan);
            }
        delayTime = delayTime ? lerp(delayTime, settings.delay, .0005) : settings.delay;
        double u = dl.tap(delayTime), w = dr.tap(delayTime * 2 / 3);
        dl.push(l + settings.feedback * w);
        dr.push(h + settings.feedback * u);
        l += u * p[Echo];
        h += w * p[Echo];
        double z[4];
        constexpr double times[] = {.0297, .0371, .0437, .0531};
        for (int i = 0; i < 4; i++)
            z[i] = room[i].tap(times[i] * sr);
        double sum = (z[0] + z[1] + z[2] + z[3]) * .5;
        for (int i = 0; i < 4; i++)
            room[i].push(.32 * (i % 2 ? l : h) + settings.decay * (sum - z[i]));
        level += .002 * (p[Gain] - level);
        // Keep the original patch and lower levels unchanged. Extra output trim
        // follows the smoothed Level control, after the synth's tonal saturation.
        const double boost = 1.0 + 1.5 * std::max(0.0, level - .57) / .43;
        const auto output = [&](double signal) {
            const double value = .87 * sat(level * signal) * boost;
            constexpr double knee = .75, headroom = .23;
            const double excess = std::abs(value) - knee;
            if (excess <= 0) return static_cast<float>(value);
            const auto peak = knee + headroom * excess / (headroom + excess);
            return static_cast<float>(std::copysign(peak, value));
        };
        return {output(l + p[Space] * (z[0] + z[2])), output(h + p[Space] * (z[1] + z[3]))};
    }
};
} // namespace studio::helix13
