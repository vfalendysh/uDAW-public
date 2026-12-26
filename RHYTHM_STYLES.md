# Auto Drummer and Auto Bass

Both generators use the same 60 original styles. Pick a style and **Main**, **Verse**, **Chorus**, or **Breakdown** for each range you generate. Verse plays more sparsely, Chorus opens up the drums and adds bass activity, and Breakdown strips the part back. **Soft**, **Normal**, and **Aggressive** change how hard the player hits. **Complexity** controls rhythmic detail independently.

Auto Drummer has **None**, **Some**, and **Frequent** fills. Some adds a fill every four generated bars and Frequent every two. When **Follow the backing mix** is on, those settings also allow fills at energy changes. A generated clip can be opened in **Edit drummer region** to change its variation and turn a particular fill on or off.

Auto Bass can read the project's Chord Track or an existing MIDI harmony track. A Groove Track can lock it to kick hits for each bar, and the style supplies the rhythm when there are no kicks. A low Complexity setting keeps the bass on the root. The existing Held Roots, Pulse, and Walking shortcuts are also available.

Jazz, blues, bossa nova, and selected Latin styles each offer four additional choices in **Variation**. Auto Drummer and Auto Bass share the names and use separate parts written for each groove.

| Styles | Additional variations |
| --- | --- |
| Jazz | Two-beat swing, Swing ride comping, Late-night swing, Swing turnaround |
| Texas Shuffle, Blues Shuffle, Slow Blues | Shuffle pocket, Straight blues, Slow blues triplets, Blues turnaround |
| Bossa Nova | Soft bossa, Bossa cross-stick, Bossa anticipation, Bossa turnaround |
| Salsa and Mambo | 3-2 clave, 2-3 clave, Latin tumbao, Latin turnaround |
| Samba | Samba partido alto, Samba de roda, Samba surdo, Samba turnaround |
| Afro-Cuban 6/8 | 6/8 bell pattern, 6/8 rumba pocket, 6/8 bass pulse, 6/8 turnaround |

Clave choices alternate their two sides on successive project bars, so separately generated parts line up with the arrangement. For a guitar part with room between phrases, try **Two-beat swing**, **Shuffle pocket**, or **Soft bossa**. The original Main, Verse, Chorus, and Breakdown patterns keep their existing behavior.

| Family | Styles |
| --- | --- |
| Rock and metal | Rock, Half-Time, Classic Rock, Hard Rock, Punk, Indie Rock, Metal, Double Kick Metal, Grunge |
| Pop | Pop, Pop Rock, Power Pop, Pop Ballad, Synth Pop, New Wave |
| Funk and soul | Funk, Detroit Soul, Soul, Neo Soul, Gospel, Funk Rock, Disco, Boogie |
| Blues and country | Texas Shuffle, Blues Shuffle, Slow Blues, Country Train, Alt Country, Folk Rock |
| Jazz | Swing, Jazz Brushes, Bebop, Big Band, Jazz Ballad, Jazz Fusion |
| Reggae and ska | One Drop, Steppers, Ska, Dub, Dancehall |
| Latin and African | Bossa Nova, Samba, Salsa, Mambo, Afrobeat |
| Hip-hop and R&B | Boom Bap, Lo-Fi Hip-Hop, Trap, Drill, R&B |
| Electronic | House, Techno, UK Garage, Drum and Bass, Breakbeat, Downtempo |
| Odd and compound meter | Afro-Cuban 6/8, Waltz, Five-Beat Groove, Seven-Beat Groove |

Set the meter in the project or Override Track when using a style associated with a particular meter. The generator follows the meter of each bar. It leaves the project tempo and meter as set.

## Pattern storage

[RhythmStyles.h](https://github.com/vfalendysh/uDAW-public/blob/v0.7.50/Source/Daw/RhythmStyles.h) is the bundled style library. Each entry defines drum voices and bass rhythm in musical subdivisions, a timing grid, and bass articulation. The generators turn the selected variation into MIDI notes measured in beats. Playback and MIDI export can use the project's current tempo map. Standard MIDI files remain an interchange format for the generated parts.

A future preset file can reference a stable style ID and store variation, feel, complexity, and fill settings. Keeping those settings separate from the notes lets a preset be applied to a new bar range or chord progression. Project format 37 preserves the original region variations. Format 41 applies when an alternate drummer variation is present in the arrangement or retained history. Generated bass and drum notes remain editable MIDI.
