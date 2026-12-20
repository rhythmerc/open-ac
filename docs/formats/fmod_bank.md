# FMOD Studio banks

Assetto Corsa's sounds: a car's `sfx/<name>.bank` and the game's `content/sfx/common.bank`, built with FMOD Studio
1.08 (the SDK's "Audio Pipeline 1.9"). Read by `formats/fmod/bank.h` (the tree, the samples) and
`formats/fmod/events.h` (the events). `open-ac --bank <file>` lists a bank's samples and events;
`--bank-values rpms=6000,throttle=1` adds what each event plays at those values.

✔ marks facts checked on the install's files (179 banks: every car's, mods included, and `common.bank`); the fields
were found by matching the SDK's FMOD project (`sdk/audio/ac_fmod_sdk_1_9`, its `Metadata/*.xml`) against the stock
`tatuusfa1.bank` built from it. ❓ marks what is read so but not yet confirmed.

## Names: GUIDs.txt

✔ The game's `content/sfx/GUIDs.txt` (a mod's beside its bank) lines each a GUID in braces, a space and a path:
`bank:/<name>`, `event:/cars/<car folder>/<event>`, `bus:/...`, `vca:/...`, `snapshot:/...`. The banks hold no names
for their events (their string table is empty: `STDT` and `STBL` of 0 bytes); a car's events are found by their path
here, then by GUID in whichever bank holds them. Some cars share another's bank: `abarth500_s1` has its own
`bank:` and `event:` lines with the GUIDs of `abarth500`'s.

✔ A mod's `sfx` folder may hold other banks beside its own (`mazda_miata_na_k24_swap` carries three of Kunos's Miata
banks next to `mazda_miata_na_k24_swap.bank`, whose events only that one holds). The car's bank is the one named as
its folder, else the first its `GUIDs.txt` names in a `bank:/` line (`common` and `showroom` aside), else the first
by name (`sound::car_bank`): never the folder's listing order, which differs on a headset.

✔ A car folder's events (the pipeline's list): `engine_int`, `engine_ext`, `bodywork`, `gear_int`, `gear_ext`, `wind`,
`wheel`, `skid_int`, `skid_ext`, `gear_grind`, `backfire_int`, `backfire_ext`, `horn`, `door`, `tractioncontrol_int`,
`tractioncontrol_ext`, `transmission`, `turbo`, `limiter` (a car may leave out the optional ones).

## The tree

✔ A RIFF file of type `FEV `: each chunk four letters and a u32 size (little-endian), its payload padded to an even
size; `RIFF` and `LIST` chunks start with four letters of type and hold chunks. The top level: `FMT ` (8 bytes), a
`LIST PROJ` with the project's objects, and `SND ` with the samples. In `PROJ`, each kind of object is a list of
lists (`LIST EVTS` of `LIST EVNT`, ...), each list first a `LCNT` chunk (u32: how many follow).

✔ Every object starts with its GUID: the same GUID as the project's object (the XML's `id`), stored with its first
three fields little-endian (Windows' order).

| List | Each | Holds |
|---|---|---|
| `EVTS` | `EVNT` (`EVTB`) | an event: its timeline, its master bus, its parameters (see "Events") |
| `TLNS` | `TMLN` (`TLNB`) | a timeline and the instruments on it |
| `PMLS` | `PMLO` (`PMLB`) | a parameter sheet: instruments placed along a parameter, each its GUID, start and length (f32, the parameter's units) |
| `PRMS` | `PARM` (`PRMB`) | a parameter: its name and range |
| `CTRS`, `CRVS`, `MPGS` | `CTRL`, `CURV`, `MAP ` | automation: a property by a parameter, through a curve's points |
| `WAIS` | `WAIT` (`WAIB`, `INST`) | a wave instrument: its audio file; `INST` its own values (volume, pitch, loop, the value it is pitched from) |
| `MUIS` | `MUIT` (`MUIB`, `PLST`, `INST`) | a multi instrument: its playlist of instruments |
| `WAVS` | `WAV ` | an audio file: its GUID, u32 12, u16 the bank's number (0), u16 its sample in the FSB5 |
| `IBSS`, `GBSS`, `MBSS`, `BEFX`, `MODS` | | buses, effects, modulators |

✔ An array (in many chunks): a u16 of 2n + 1 for n elements, then, when n > 0, a u16 of each element's size and the
elements. An empty array is the u16 1 alone.

## Events

✔ Checked field by field on the Tatuus (its 19 events, 62 wave instruments, 76 curves against the project), and read
on all 178 car banks of the install. Offsets are from the chunk's payload.

| Chunk | Fields |
|---|---|
| `EVTB` | +0 the event; +16 16 zero bytes; +32 its timeline; +48 its mixer input; +64 its master bus; +80 u32 0x7FFFFFFF; +84 u32 128; +88 u32 0; +92 a byte; +93 an array of its parameters' GUIDs (16 each); after it u32 0, then f32 its Doppler scale (%: 0 none, 100 the physical shift; 150 on every `wheel` event, 175 on every `wind`) |
| `PRMB` | +0 the parameter; +17 a byte, its kind (0 one the game sets, 1 distance, 2 the cone angle); +21 u16 its name's length; +23 the name (no end zero); then f32 its least, greatest and starting value; then an array of one GUID (its own) |
| `PMLB` | a parameter sheet: +0 its GUID; +16 its parameter; +32 its event; +48 an array (24 each) of instruments placed on it: the instrument's GUID, f32 start, f32 length (in the parameter's units) |
| `WAIB` | a wave instrument: +0 its GUID; +16 its audio file's (the `WAV ` chunk's) |
| `MUIB`, `PLST` | a multi instrument: `MUIB` its GUID; `PLST` +0 u32 2, +4 u32 1, +8 an array (20 each) of its instruments, each a GUID and an f32 (1) |
| `INST` | (123 bytes, in both) +16 f32 its volume (dB); +20 f32 its pitch (semitones); +24 u32 0xFFFFFFFF when it loops, 0 when it plays once; +33 f32 its trigger probability (%); +53 the parameter its pitch follows (zeros: none); +69 f32 that parameter's value at which it plays at its own pitch (1 when none); +83 the group bus it plays into; +115 f32 its start offset (% of its sample) |
| `GBSB` | a group bus: +0 its GUID; +18 the bus it outputs to (another group or the event's master) |
| `MBSB` | an event's master bus: +0 its GUID |
| `IBSB` | an input bus (in a car's bank, one per event: the event's mixer input, `EVTB` +48): +0 its GUID; +18 the group it feeds, one of the common bank's (`bus:/grp_...` in `GUIDs.txt`) |
| `BUS ` | (after a group's or master's) +5 two arrays of GUIDs (its effects; its panner), then u16 8 and f32 its volume (dB) |
| `BEFB` | an effect on a bus: +0 its GUID; +20 u32 its kind (27 the 3D panner, 3 a low-pass, 28 a three-band EQ; 12 and 19 seen, not read) |
| `PMEF` | (after the `BEFB`) the effect's values. A low-pass's and an EQ's: u32 how many, then each a u32 (0 a float, 1 an integer) and the value: the low-pass's cutoff (Hz) and resonance; the EQ's low, middle and high gains (dB), its low and high crossovers (Hz), its crossovers' slope. The 3D panner's (168 bytes): +94 u32 its distance rolloff (0 linear squared, 3 inverse tapered); +102 f32 its least distance, +110 its greatest (m); +126 f32 its sound size (m); +134 f32 its least extent (degrees) |
| `PROP` | (in an object's `LIST PRPS`) +0 u32 the property; +8 its value map; +24 an array of its curves' GUIDs |
| `MAP ` | a value map: +0 its GUID; +16 an array (8 each) of pairs, f32 the curve's value and the property's |
| `CURV` | a curve: +0 and +16 its GUID; +32 an array (16 each) of points: f32 position (the parameter's units; on a timeline u32 frames at 48 kHz), f32 value, f32 shape (0 straight), u32 0 |
| `TLNB` | (in `LIST TMLN`) an event's timeline: +0 its GUID; +16 its event; from +32 five arrays: instruments that loop and instruments that play once (24 each: the instrument, u32 its start, u32 its length), one not read (empty on the Tatuus), its loop regions (22 each: the region's GUID, u32 its start, u16), one not read (empty). Positions in frames at 48 kHz |
| `TRNB` | (in the timeline's `LIST TRNS`, `LIST TRAN`) a transition: +0 the region it leaves from; +16 the one it goes to; +32 u32 the frame it leaves at (the region's end), +36 the same; +40 u32 1; then f32 100 (its probability, %) |
| `MODU` | (in `LIST MODS`) a modulator: +0 its GUID; +16 the instrument it shapes; +32 u32 the property (0 volume, 1 pitch) ❓; +36 u32 its kind (0 an envelope, 1 random) ❓. An envelope (76 bytes): +42 f32 its starting level on the fader's scale (-42: silence); +54 f32 its attack (s); +58, +62 f32 1; +66 f32 its release (s). Random (50 bytes): +42 and +46 f32 minus and plus half its amount (semitones) |
| `CTRL` | a controller: +0 its curve; +16 the object it moves (instrument, bus or effect); +32 the parameter (or the event's timeline: then it follows the clock); +48 its curve again; +64 u32 the property |

✔ The properties: 0 volume, 1 pitch, 4 an instrument's fade in or out (a share, 0 to 1), 1000 + k an effect's k-th
value (1000 a low-pass's cutoff). A curve's values are on a scale of its own, turned into the property's by its `PROP`'s map, straight
between the pairs: volume from the fader's scale (-42 to 10) to dB (-80 to 10: -42 is -80 dB, silence, -20 is
-20 dB); pitch from -1..1 to -24..24 semitones; a cutoff from 0..10 to 10..22,000 Hz; a fade one to one. Where an
object has no `PROP` for a property its curve's values are the property's own. Before a curve's first point its value
is the first's, after the last the last's.

✔ The Tatuus's engine: the load and coast groups (`500ss load`, `500ss coast`, their exhausts) each have a volume
curve on `throttle` (load: the fader's bottom at 0.1, 0.39 dB at 0.95); each recording sits along `rpms` over the
range it covers, overlapping its neighbors, with fade curves where they overlap, plays at its own pitch at its `rpms`
reference and loops; the limiter's recording fades in from 6260 to 6360 rpm.

✔ The 3D panner's values: 17 of the Tatuus's 18 panners match the project (the other has 20 m where the project
says 25); the rolloff is 0 or 3 on every panner of the install (4,309). The rolloff's codes 1 (linear) and 2
(inverse) are FMOD's order for the others, not seen. The panner is among an event master bus's effects
(`engine_ext`'s: 6 to 350 m, inverse tapered).

✔ The Tatuus's timelines against the project: the horn's one recording from 0 for 3.36 s with a loop region over
it, the limiter's for 4 s, `gear_grind`'s region from 0.35 s; the envelopes' attack and release and the random pitch's
amount (6.25 semitones in the project, ±3.125 here) as written. Which of `MODU` +32 and +36 is the property and which
the kind is not settled: every modulator seen is an envelope on volume or random pitch.

✔ The Tatuus's low-passes and EQs against the project: the cutoffs (3100 Hz as written; 2000 where the project leaves
it unset) and resonance 1; each EQ's gains and crossovers (400 and 4000 Hz where the project leaves them unset), slope
0. Its low-passes follow `Event Cone Angle` (open in front, down to 4.5 kHz behind on the limiter). Over the
install's banks: 4,309 panners, 541 EQs, 472 low-passes (cutoffs 3100, 2000 and one 22,000), 52 effects of kind 12
and 9 of kind 19. The common bank's surface events fade their recordings in and out on the timeline (0.1 s at each
end).

✔ 64 of the Tatuus's 66 buses have the project's volume; two event masters do not (one -2 dB where the project
has 0, one 0 where it has -3), not explained.

What open-ac does with these, not read from the files (`evaluate`):
- An instrument placed on a sheet sounds while its parameter is in [start, start + length).
- Its gain: its own volume, its group's and on to the master's, each with its volume curves, in dB, then its
  event's input's group in the common bank and that group's parents (`IBSB`, `GBSB`, their volumes); a fade
  multiplies; a volume at the fader's bottom (-80 dB) silences whatever else adds.
- Its playback rate: 2 to the power of its pitch in semitones over 12, times the followed parameter's value over its
  reference value.
- A curve's shape s bends the way from a point to the next: the share t of the way is raised to 2^s. Measured against
  the game (docs/SOUND.md, "Checking against the game"): the Abarth 500's wind (its volume over speed bent by 0.226)
  and its rolling tires (by -0.607) follow the game's levels from 50 to 110 km/h within 0.7 and 1.5 dB with this
  bend; with (1 + s) / (1 - s) the wind was 1 to 7 dB under the game's and the tires 16 to 31 dB over.
- An instrument on the timeline sounds while the event's clock (seconds since it started) is in [start, start +
  length); the clock goes back to a loop region's start on reaching its end.

Played by open-ac: docs/SOUND.md.

A multi instrument that plays once of instruments that loop goes on while in its range, as the one chosen loops (the engine
notes of the Porsche 911 RSR 2017, 911 GT1 and 935: 42 instruments; read as playing once, a note fell silent with the revs
held and rang on past its range once they left it).

❓ Not read yet: the limiter's least and greatest time between plays (160 and 440 ms in the project; not found in the
bank's `INST`), an envelope's sustain and its curve shapes, effects of kinds 12 and 19, `PEFF` (one on the Tatuus), the multi instrument's own
instruments' volume and pitch (their samples are taken; one is chosen per play), `INST` +28 (1 when it loops), +73
(0 on every instrument seen), +99 and +103 (2 or 3).

## Samples

✔ The `SND ` chunk holds an FSB5 a few bytes in (aligned: its `FSB5` magic within the chunk). Its header, 60 bytes:
`FSB5`, u32 version (1), u32 samples, u32 the sample headers' size, u32 the name table's, u32 the data's, u32 the
codec (2: 16-bit PCM, little-endian, interleaved: every bank of the install), then 32 bytes not read. The sample
headers, the name table and the data follow it, in that order, to the end of the chunk.

✔ Each sample's header: a u64 (bit 0 records follow; bits 1-4 the rate's code, 8 for 44,100 Hz, every sample of the
install; bits 5-6 the channels', 0 mono and 1 stereo; bits 7-33 the data's offset in 32-byte units from the data's
start; bits 34-63 its frames), then while records follow, each a u32 (bit 0 another follows, bits 1-24 its size, bits
25-31 its kind) and that many bytes. Kinds seen: 3 (8 bytes, 29 samples) the sample's loop, its first and last frame;
4 named markers ("Loop Start"); 13 (4 bytes, every sample) an f32 under 1; 5 (4 to 16 bytes of u32, each 0 or the
sample's frames; meaning not known). A sample's data runs to the next one's offset (or the data's end), its frames
times channels times 2 bytes of it the PCM.

✔ The name table: a u32 offset per sample (from the table's start), then the names, each ending in a zero: the audio
file's name without folder or extension. Every sample's rate, channels and length match its audio file in the SDK's
project (58 of the Tatuus's 58).
