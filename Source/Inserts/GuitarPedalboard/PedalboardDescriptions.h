#pragma once

#include "PedalboardExtras.h"
#include <cstdint>

namespace studio
{
struct PedalReference
{
    const char* model = nullptr;
    std::uint32_t enclosure = 0;
};

inline constexpr PedalReference pedalReference(PedalType type)
{
    switch (type)
    {
        case PedalType::tuner: return {"Boss TU-3 Chromatic Tuner", 0xffe2e1dcu};
        case PedalType::gate: return {"Boss NS-2 Noise Suppressor", 0xffd6d4cfu};
        case PedalType::blues: return {"Boss BD-2 Blues Driver", 0xff285ab2u};
        case PedalType::super: return {"Boss SD-1 Super OverDrive", 0xffeac31fu};
        case PedalType::delay: return {"Boss DD-3 Digital Delay", 0xffe9e8e0u};
        case PedalType::reverb: return {"Boss RV-6 Reverb", 0xff282826u};
        case PedalType::metal: return {"Boss MT-2 Metal Zone", 0xff25252au};
        case PedalType::hyperFuzz: return {"Boss FZ-2 Hyper Fuzz", 0xffa6a4a9u};
        case PedalType::chorus: return {"Boss CE-2 Chorus", 0xff6aabd0u};
        case PedalType::tremolo: return {"Boss TR-2 Tremolo", 0xff668654u};
        case PedalType::flanger: return {"Boss BF-2 Flanger", 0xff9c81b1u};
        case PedalType::compressor: return {"MXR Dyna Comp", 0xffbd302du};
        case PedalType::wah: return {"Dunlop GCB95 Cry Baby", 0xff262628u};
        case PedalType::phaser: return {"MXR Phase 90", 0xffda6a2du};
        case PedalType::booster: return {"MXR Micro Amp", 0xffe1ded7u};
        case PedalType::polyPitch: return {"DigiTech Drop", 0xffb92831u};
        case PedalType::transparentDrive: return {"Paul Cochrane Timmy", 0xff435b93u};
        case PedalType::americanDrive: return {"Vemuram Jan Ray", 0xff8d653du};
        case PedalType::goldDrive: return {"Klon Centaur", 0xffc4a46bu};
        case PedalType::midDrive: return {"Ibanez TS808 Tube Screamer", 0xff15934fu};
        case PedalType::hardClip: return {"Boss DS-1 Distortion", 0xffeb731eu};
        case PedalType::filteredClip: return {"Pro Co RAT", 0xff242527u};
        case PedalType::chordHold: return {"Electro-Harmonix Freeze", 0xffaeb4afu};
        case PedalType::acousticSim: return {"Boss AC-3 Acoustic Simulator", 0xffd8ab48u};
        case PedalType::pitchVibrato: return {"Boss VB-2 Vibrato", 0xff5290bdu};
        case PedalType::slicer: return {"Boss SL-2 Slicer", 0xff348fa8u};
        case PedalType::octaveMixer: return {"Electro-Harmonix Micro POG", 0xffc1c4bdu};
        case PedalType::sustainFuzz: return {"Electro-Harmonix Big Muff Pi", 0xffb4b5aeu};
        case PedalType::tapeHeads: return {"Boss RE-20 Space Echo", 0xff2d413bu};
        case PedalType::bucketEcho: return {"Electro-Harmonix Deluxe Memory Man", 0xffb0b3aau};
        case PedalType::filterMatrix: return {"Electro-Harmonix Deluxe Electric Mistress", 0xff9fae99u};
        case PedalType::diodeDrive: return {"MXR Distortion+", 0xffd3ad26u};
        case PedalType::deepChorus: return {"Electro-Harmonix Small Clone", 0xff71658bu};
        case PedalType::chainsaw: return {"Boss HM-2 Heavy Metal", 0xff333132u};
        case PedalType::dimension: return {"Boss DC-2 Dimension C", 0xffa293bbu};
        case PedalType::dualDigital: return {"Boss DD-20 Giga Delay", 0xffcbc9c5u};
        case PedalType::turboDrive: return {"Boss DS-2 Turbo Distortion", 0xffdb691eu};
        case PedalType::blendDrive: return {"Boss OS-2 OverDrive/Distortion", 0xffe7b614u};
        case PedalType::bassChorus: return {"Boss CEB-3 Bass Chorus", 0xff72a7adu};
        case PedalType::bassLimit: return {"Boss LMB-3 Bass Limiter Enhancer", 0xff548eb8u};
        case PedalType::bassSynth: return {"Boss SYB-5 Bass Synthesizer", 0xff747e9bu};
        case PedalType::expressionPitch: return {"DigiTech Whammy", 0xffb82930u};
        case PedalType::compactReverb: return {"Electro-Harmonix Holy Grail Nano", 0xffb7b9b1u};
        case PedalType::pitchEcho: return {"EarthQuaker Devices Rainbow Machine", 0xffbd6890u};
        case PedalType::biasFuzz: return {"ZVEX Fuzz Factory", 0xffb4ba9eu};
        case PedalType::octaveOrgan: return {"Electro-Harmonix POG2", 0xffb32f38u};
        case PedalType::graphicEq: return {"Boss GE-7 Equalizer", 0xffddddd3u};
        case PedalType::vintageFuzz: return {"Dallas-Arbiter Fuzz Face", 0xffa93738u};
        case PedalType::twinDrive: return {"Analog Man King of Tone", 0xff6c4589u};
        case PedalType::spectrumDrive: return {"Nobels ODR-1", 0xff527754u};
        case PedalType::keyHarmony: return {"Boss PS-6 Harmonist", 0xff4ca1b1u};
        case PedalType::ivoryLift: return {"Friedman Buxom Boost", 0xffeae3d3u};
        case PedalType::violetSweep: return {"Warm Audio Mutation Phasor II", 0xffb8bdc5u};
        case PedalType::blueRelay: return {"EarthQuaker Devices Dispatch Master", 0xff1266afu};
        case PedalType::amberSustain: return {"Boss DF-2 Super Feedbacker & Distortion", 0xfff6a522u};
        case PedalType::midnightMotion: return {"Walrus Audio M1", 0xff143661u};
        case PedalType::openDrive: return {"Fulltone OCD", 0xffe5dfcbu};
        case PedalType::aquaChorus: return {"MXR M234 Analog Chorus", 0xff138dc2u};
        case PedalType::parallelDrive: return {"Voodoo Lab Sparkle Drive", 0xff262a27u};
        case PedalType::crimsonOverdrive: return {"Fender Santa Ana Overdrive", 0xff941b36u};
        case PedalType::goldCascade: return {"Fender Pugilist Distortion", 0xffe5ad2du};
        case PedalType::radioCut: return {"Ibanez LF7 Lo-Fi Tone-Lok", 0xffbcbec3u};
        default: return {};
    }
}

inline constexpr const char* relatedPedalSearchNames(PedalType type)
{
    switch (type)
    {
        case PedalType::tuner: return "Peterson Strobe StroboStomp HD";
        case PedalType::compressor: return "Xotic SP Compressor";
        case PedalType::delay: return "TC Electronic ND-1 Nova Delay";
        case PedalType::reverb: return "Strymon BigSky Big Sky";
        default: return "";
    }
}

struct PedalDescription
{
    const char* sound;
    const char* inspiration;
    const char* controls = nullptr;
};

inline constexpr PedalDescription describePedal(PedalType type)
{
    switch (type)
    {
        case PedalType::tuner: return {"Check tuning in chromatic, guitar, or bass mode, with a reference-pitch control.", "stompbox tuners"};
        case PedalType::gate: return {"Reduce or mute the signal as it drops below a threshold.", "threshold noise gates"};
        case PedalType::blues: return {"Go from light breakup to warmer crunch by changing how hard you pick.", "touch-sensitive overdrive"};
        case PedalType::super: return {"Add an uneven clipping character with a firm attack and more edge on louder notes.", "asymmetric diode overdrive"};
        case PedalType::distortion: return {"Add a bright, forward grind that keeps picked notes distinct in a riff.", "three-knob distortion pedals"};
        case PedalType::delay: return {"Make repeats in clean, colored, reverse, or modulated voices.", "multimode digital delays"};
        case PedalType::reverb: return {"Add anything from a short room to a modulated or pitched tail.", "studio and pedal reverbs"};
        case PedalType::equalizer: return {"Make broad bass, mid, and treble adjustments and match the output level.", "three-band tone controls"};
        case PedalType::metal: return {"Shape a saturated sound with a sweepable midrange for scooped or focused riffs.", "high-gain distortion with active EQ"};
        case PedalType::fuzz: return {"Flatten pick peaks into a thick, ragged sustain.", "transistor fuzz pedals"};
        case PedalType::overdrive: return {"Push a clean tone into soft clipping and trim the top end with Tone.", "soft-clipping overdrive"};
        case PedalType::hyperFuzz: return {"Blend an upper-octave edge into a dense, high-gain fuzz.", "aggressive octave fuzz circuits"};
        case PedalType::chorus: return {"Thicken chords with Classic or Wide chorus, or use Vibrato for pitch movement.", "modulated delay-line chorus"};
        case PedalType::tremolo: return {"Pulse the level at a regular rate, from a slight flutter to a deep dip.", "amp tremolo"};
        case PedalType::flanger: return {"Sweep a short delay against the original and raise Feedback for a metallic edge.", "regenerative analog-style flanging"};
        case PedalType::harmonist: return {"Layer a fixed third, fourth, fifth, or octave with the note you play.", "fixed-interval pitch shifters"};
        case PedalType::synth: return {"Turn single-note guitar lines into filtered sine, triangle, or pulse tones.", "guitar-triggered monophonic synthesizers"};
        case PedalType::compressor: return {"Even out notes, add sustain, or blend compression with your dry attack.", "stompbox compressors and parallel studio compression"};
        case PedalType::wah: return {"Sweep a resonant filter by hand, by expression pedal, or with your playing dynamics.", "treadle wah and auto-wah"};
        case PedalType::phaser: return {"Sweep moving notches through the tone with four to twelve stages and several sweep shapes.", "multi-stage phase shifters"};
        case PedalType::booster: return {"Raise the level or select a brighter or warmer push into the next pedal.", "clean and colored boost circuits"};
        case PedalType::polyPitch: return {"Transpose the signal in semitone steps or jump an octave up or down.", "polyphonic drop-tuning and octave pedals"};
        case PedalType::swell: return {"Soften the front of each note for bowed-like attacks or use manual volume.", "automatic volume swells and volume pedals"};
        case PedalType::rotary: return {"Blend a spinning horn and drum with slow and fast speeds.", "rotating-speaker cabinets"};
        case PedalType::vibe: return {"Add an uneven, throbbing sweep to sustained chords and single notes.", "lamp-modulated phase shifters"};
        case PedalType::transparentDrive: return {"Add light grit while keeping the attack clear. Adjust bass, treble, and clipping style.", "open-voiced overdrive with active tone shaping"};
        case PedalType::americanDrive: return {"Add bright breakup with adjustable saturation and separate bass and treble.", "small American-style amps pushed past clean"};
        case PedalType::goldDrive: return {"Blend a clear attack with clipped mids for a lift that can push the next stage.", "parallel clean-and-clipped overdrive"};
        case PedalType::midDrive: return {"Tighten the lows and emphasize the mids before a drive or amp.", "mid-hump soft-clipping overdrive"};
        case PedalType::hardClip: return {"Add a sharp-edged crunch and use Tone to soften or brighten it.", "hard-clipping diode distortion"};
        case PedalType::filteredClip: return {"Add grainy hard clipping and roll off the upper edge with Filter.", "filtered hard-clipping distortion"};
        case PedalType::split: return {"Send the signal through two paths, or split lows and highs at a crossover frequency.", "parallel pedal routing and active crossovers"};
        case PedalType::routeMix: return {"Bring both paths back together with independent levels, pans, and polarity.", "two-channel line mixers"};
        case PedalType::chordHold: return {"Freeze a chord into a sustained layer with latch and momentary modes.", "sound-freeze pedals"};
        case PedalType::acousticSim: return {"Give electric guitar a lighter acoustic texture with body and brightness controls.", "acoustic body and piezo voicings"};
        case PedalType::stereoDetune: return {"Spread slightly sharp and flat copies around the original signal for width.", "studio micro-pitch doubling"};
        case PedalType::harmonicTremolo: return {"Pulse the low and high bands against each other and set where they cross.", "split-band amp tremolo"};
        case PedalType::pitchVibrato: return {"Move the pitch itself for a gentle wobble or a more pronounced bend.", "modulated delay-line vibrato"};
        case PedalType::slicer: return {"Chop held chords into even, skipped, syncopated, or burst patterns.", "tempo-synced rhythmic gates"};
        case PedalType::feedback: return {"Fade in a sustained fundamental or harmonic without turning up a speaker.", "amp feedback and electronic sustainers"};
        case PedalType::octaveMixer: return {"Blend the dry signal with independent voices one octave above and below.", "three-way octave pedals"};
        case PedalType::sustainFuzz: return {"Give notes a thick, compressed tail that carries through long leads.", "multi-stage sustain fuzz"};
        case PedalType::tapeHeads: return {"Combine tape echo heads and add wear, flutter, or a spring tail.", "multi-head tape echo and spring units"};
        case PedalType::bucketEcho: return {"Add dark repeats with moving delay, and push the input for more grit.", "bucket-brigade delay pedals"};
        case PedalType::filterMatrix: return {"Dial in comb-filter color for a metallic sweep or a tucked-back texture.", "short-delay comb filters"};
        case PedalType::diodeDrive: return {"Add a focused clipped edge with simple Drive and Level controls.", "diode-clipping drive circuits"};
        case PedalType::deepChorus: return {"Add a moving chorus layer with fast access to shallow and deep voices.", "two-voice analog-style chorus"};
        case PedalType::bassDi: return {"Blend clean bass and drive under a three-band EQ for direct recording.", "parallel bass DI preamps"};
        case PedalType::chainsaw: return {"Push a dense, buzzy distortion with strong low and high color controls.", "high-gain distortion with boosted bass and treble"};
        case PedalType::dimension: return {"Spread chords into a stereo field with four fixed modulation settings.", "preset stereo widening for guitar"};
        case PedalType::touchEcho: return {"Play softer or harder to change the timing of a dispersed echo trail.", "diffused performance delay"};
        case PedalType::dualDigital: return {"Offset two delay taps and shape the repeats with modulation and high cut.", "dual digital delay lines"};
        case PedalType::overtone: return {"Blend even or odd harmonics in with the dry sound.", "harmonic exciters and waveshapers"};
        case PedalType::turboDrive: return {"Switch between a more restrained grind and a harder, more saturated voice.", "dual-mode distortion pedals"};
        case PedalType::blendDrive: return {"Sweep between softer overdrive and harder distortion with a blend control.", "blended overdrive and distortion circuits"};
        case PedalType::crunchLead: return {"Switch between a tighter rhythm crunch and a higher-gain lead voice.", "two-channel amp-style drive"};
        case PedalType::warpDelay: return {"Let the repeats swell into a wavering trail as feedback builds.", "modulated feedback delays"};
        case PedalType::glitchDelay: return {"Repeat short slices as stutters, with an option to alternate them across stereo.", "buffer repeats and glitch sampling"};
        case PedalType::keyHarmony: return {"Add an interval in a major or minor key, or switch to a fixed bend.", "key-aware guitar harmonizers"};
        case PedalType::keyedGate: return {"Gate a noisy chain using the cleaner signal from the board input.", "sidechain noise gates"};
        case PedalType::bassChorus: return {"Add movement above an adjustable cutoff while keeping bass lows steady.", "bass chorus with a filtered wet path"};
        case PedalType::bassLimit: return {"Tame bass peaks and bring out detail with Enhance.", "bass limiter and enhancer pedals"};
        case PedalType::bassSynth: return {"Switch among sine, saw, and pulse voices at the played pitch or an octave below.", "monophonic analog-style bass synths"};
        case PedalType::expressionPitch: return {"Bend between heel and toe with an on-screen treadle or expression input.", "treadle pitch-shifting pedals"};
        case PedalType::octaveFuzz: return {"Stack an upper octave with fuzz or switch either effect on by itself.", "independently switched octave and fuzz circuits"};
        case PedalType::resonantDistortion: return {"Shape the edge of a driven tone with a resonant filter.", "resonant-filter distortion"};
        case PedalType::compactReverb: return {"Pick a spring, hall, or flanged tail and set the wet level.", "compact multi-voice reverb pedals"};
        case PedalType::parametricEq: return {"Adjust both shelves and place the mid band exactly where a cut or boost is needed.", "studio parametric equalizers"};
        case PedalType::ringMod: return {"Add a metallic clang from a carrier tone, with optional sweep.", "carrier-based ring modulation"};
        case PedalType::loFi: return {"Reduce bit depth and sample rate, then blend in noise or soften the top end.", "early low-resolution digital audio"};
        case PedalType::looper: return {"Record and layer phrases, then play them forward, backward, or at half speed.", "phrase loopers and tape-loop playback"};
        case PedalType::scaleHarmony: return {"Add notes from a selected key and scale, including modes and melodic or harmonic minor.", "diatonic pitch harmonizers"};
        case PedalType::pitchEcho: return {"Shift the pitch on each repeat so the echoes climb or fall.", "pitch shifters in a delay feedback loop"};
        case PedalType::biasFuzz: return {"Use Bias, Gate, and Stability to go from thick clipping to sputter.", "starved-bias transistor fuzz"};
        case PedalType::octaveOrgan: return {"Mix four octave voices like stops and soften the attack for a held chord.", "organ octave stops"};
        case PedalType::graphicEq: return {"Cut or boost seven fixed bands, then match the output level.", "seven-band stompbox graphic EQ"};
        case PedalType::triChorus: return {"Blend three moving voices into a dense chorus with adjustable stereo width.", "three-voice studio chorus"};
        case PedalType::dualPitch: return {"Place two independently tuned voices up to two octaves from the dry signal.", "dual-channel pitch shifters"};
        case PedalType::vintageFuzz: return {"Choose a round, three-stage, or gated fuzz and adjust its bias.", "early transistor fuzz designs"};
        case PedalType::twinDrive: return {"Stack two stages that can each boost, overdrive, distort, or bypass.", "cascaded British-style drive stages"};
        case PedalType::spectrumDrive: return {"Turn Spectrum to reshape the lows and highs together, with an optional bass cut.", "single-knob spectrum shaping in overdrive"};
        case PedalType::openDrive: return {"Switch between low- and high-peak voicings for open breakup or a more forward drive.", "switchable-voicing overdrive circuits"};
        case PedalType::vintageBoost: return {"Choose trebly, preamp-colored, or full-range lift into the next stage.", "treble boosters and FET preamps"};
        case PedalType::envelopeFilter: return {"Sweep a low-pass, band-pass, or high-pass filter with your picking dynamics.", "pick-sensitive envelope followers"};
        case PedalType::fetComp: return {"Control peaks with fast attack, selectable ratios, and a dry blend.", "studio FET compressors"};
        case PedalType::opticalTrem: return {"Add a rounded volume pulse with adjustable rate, depth, and bias.", "optical amp tremolo"};
        case PedalType::glassforgeDrive: return {"Stack a bright boost into a glassy or blooming amp-style drive.", "treble-boosted, cascading amp preamps"};
        case PedalType::railSweep: return {"Sweep or park the flange with Manual, Width, Speed, and signed Regen.", "four-control regenerative flangers"};
        case PedalType::lowlineDrive: return {"Blend grit into the upper frequencies while preserving the dry lows.", "split-band bass overdrive"};
        case PedalType::centerlineBoost: return {"Pick a midrange frequency and lift it with a wide or focused peak.", "sweepable midrange boosters"};
        case PedalType::relayDrive: return {"Put boost before the drive for more saturation or after it for a level lift.", "reorderable boost and overdrive pedals"};
        case PedalType::twinCabinet: return {"Blend two speaker voices and spread them across stereo.", "dual guitar and bass cabinet simulators"};
        case PedalType::tailguardGate: return {"Close quickly between short notes and ease out after sustained notes. Choose Tight for quick stops throughout.", "adaptive-release noise suppressors"};
        case PedalType::clearpathGate: return {"Gate the sound after your drives by listening to the board input or local signal. Choose noise reduction or a full mute.", "clean-key noise gates and effects-loop suppressors"};
        case PedalType::ironwoodPreamp: return {"Shape clean lift and warm breakup with a three-band EQ and a boost after the gain stages.", "amp-style guitar preamps with a separate output boost"};
        case PedalType::squarefoldSynth: return {"Play one note at a time and blend four square-wave voices from two octaves down to one up.", "monophonic octave-divider guitar synthesizers"};
        case PedalType::cabinetSpin: return {"Set horn balance, mic distance, and preamp drive on a rotary cabinet that ramps between speeds.", "rotating-speaker cabinets recorded in stereo"};
        case PedalType::breakwaterReverb: return {"Set the gap before the tail, then shape its low end and brightness in Room, Plate, or Spring mode.", "studio reverbs with independent pre-delay and damping"};
        case PedalType::ivoryLift: return {"Lift the signal cleanly and tighten the lows, even with the three-band EQ bypassed.", "clean boost with active EQ"};
        case PedalType::violetSweep: return {"Sweep four phase-shift stages from a slow shimmer to a fast, resonant swirl.", "four-stage analog phasers"};
        case PedalType::blueRelay: return {"Blend delay and reverb, and let the echoes bloom into the reverb tail.", "combined delay and reverb"};
        case PedalType::amberSustain: return {"Shape a clipped lead tone and hold Feedback to sustain a note or bring up its overtone.", "momentary feedback and distortion"};
        case PedalType::midnightMotion: return {"Choose chorus, phaser, tremolo, vibrato, rotary, or filter, then use Lo-Fi to soften and roughen the modulation.", "multi-modulation pedals"};
        case PedalType::aquaChorus: return {"Blend in a warm chorus and shape the lows and highs of the wet signal.", "analog chorus with two-band tone shaping"};
        case PedalType::parallelDrive: return {"Blend a clean boost with a mid-focused overdrive to keep the front of each note clear.", "parallel clean boost and overdrive"};
        case PedalType::crimsonOverdrive: return {"Choose open breakup or a thicker lead voice. Use Boost for more drive or a clean output lift.", "two-voice FET overdrive and switchable solo boost"};
        case PedalType::goldCascade: return {"Set Gain and Tone on each side, then blend the two drives in parallel or stack them in series. Switch on Bass to fill out the lows.", "dual distortion circuits with parallel and series routing"};
        case PedalType::radioCut: return {"Use the low and high cuts to narrow the bandwidth, then add drive for small-speaker, telephone, or radio sounds.", "lo-fi band-limiting filters with guitar, drums, and mic voicings"};
        case PedalType::hushGate: return {"Set the threshold with Sensitivity and use Decay to keep sustained notes from cutting off abruptly.", "two-control analog-style noise gates", "Sensitivity (threshold dB), Decay (ms)."};
        case PedalType::contourComp: return {"Blend the dry attack with the compressed signal. The pickup switch changes how quickly the compressor grabs and recovers.", "parallel stompbox compressors with pickup voicing", "Level (dB), Sustain (%), Blend (% wet), Tone (%), Pickup (Single coil or Humbucker)."};
        case PedalType::graniteDrive: return {"Shape a coarse, high-gain rhythm distortion with separate low and high bands, or choose Focused for tighter amp-like clipping.", "grunge distortion and high-gain amp-style pedals", "Level and Drive (dB), Low and High (dB), Voicing (Ragged or Focused)."};
        case PedalType::tideChorus: return {"Layer one to four chorus voices across stereo while keeping the bass fundamentals steady.", "multivoice bass chorus", "Mix (%), Rate (Hz), Depth (%), Voices (1 to 4)."};
        case PedalType::prismFlange: return {"Sweep a short stereo delay with regeneration, choose a stepped or rising sweep, or hold the comb in Manual mode.", "programmable stereo flangers", "Rate (Hz), Depth (%), Regen (% feedback), Mix (%), Sweep (Smooth, Rise, Step, Manual)."};
        case PedalType::cascadePhase: return {"Sweep resonant notches through four or eight stages, with classic, deep, rising and stepped sweeps.", "stereo multistage phasers", "Rate (Hz), Depth (%), Regen (% feedback), Sweep (Classic, Deep, Rise, Step)."};
        case PedalType::signalDelay: return {"Set repeat level, feedback and time, then choose clean, vintage, ping-pong or short slap repeats.", "compact digital delay pedals", "Mix (%), Repeats (% feedback), Time (ms), Mode (Clean, Vintage, Ping-pong, Slap), optional tempo sync."};
        case PedalType::glimmerReverb: return {"Shape plate, room or spring reverb with separate pre-delay and damping. Modulate the tail or feed octave-up shimmer into the selected space.", "stereo reverbs with modulation and octave-up shimmer", "Mix, Decay, Low Damp, High Damp and Shimmer (%), Pre-delay (ms), Space (Plate, Room, Spring), Mode (Normal, Modulated, Shimmer)."};
        case PedalType::envelopeTremolo: return {"Make the tremolo speed up, slow down or deepen with harder playing.", "envelope-controlled tremolo", "Rate (Hz), Depth (%), Response (% sensitivity), Sweep (Faster, Slower, Deeper)."};
    }
    return {"", ""};
}
}
