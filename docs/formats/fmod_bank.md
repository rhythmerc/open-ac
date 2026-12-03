# FMOD Studio banks

Assetto Corsa's sounds: a car's `sfx/<name>.bank` and the game's `content/sfx/common.bank`, built with FMOD Studio
1.08 (the SDK's "Audio Pipeline 1.9"). Read by `formats/fmod/bank.h`; `open-ac --bank <file>` lists one.

✔ marks facts checked on the install's files (179 banks: every car's, mods included, and `common.bank`); the fields
were found by matching the SDK's FMOD project (`sdk/audio/ac_fmod_sdk_1_9`, its `Metadata/*.xml`) against the stock
`tatuusfa1.bank` built from it. ❓ marks what is read so but not yet confirmed.

## Names: GUIDs.txt

✔ The game's `content/sfx/GUIDs.txt` (a mod's beside its bank) lines each a GUID in braces, a space and a path:
`bank:/<name>`, `event:/cars/<car folder>/<event>`, `bus:/...`, `vca:/...`, `snapshot:/...`. The banks hold no names
for their events (their string table is empty: `STDT` and `STBL` of 0 bytes); a car's events are found by their path
here, then by GUID in whichever bank holds them. Some cars share another's bank: `abarth500_s1` has its own
`bank:` and `event:` lines with the GUIDs of `abarth500`'s.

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
| `EVTS` | `EVNT` (`EVTB`) | an event: its GUID, 16 zero bytes, its timeline's GUID, its mixer input's, its master's; then its parameters' GUIDs |
| `TLNS` | `TMLN` (`TLNB`) | a timeline and the instruments on it |
| `PMLS` | `PMLO` (`PMLB`) | a parameter sheet: instruments placed along a parameter, each its GUID, start and length (f32, the parameter's units) |
| `PRMS` | `PARM` (`PRMB`) | a parameter: its range |
| `CTRS`, `CRVS`, `MPGS` | `CTRL`, `CURV`, `MAP ` | automation: a property by a parameter, through a curve's points |
| `WAIS` | `WAIT` (`WAIB`, `INST`) | a wave instrument: the audio file's GUID (`WAIB` +16); `INST` the instrument's own values (its pitch's reference value, its start offset) |
| `MUIS` | `MUIT` (`MUIB`, `PLST`, `INST`) | a multi instrument: its playlist of instruments |
| `WAVS` | `WAV ` | an audio file: its GUID, u32 12, u16 the bank's number (0), u16 its sample in the FSB5 |
| `IBSS`, `GBSS`, `MBSS`, `BEFX`, `MODS` | | buses, effects, modulators |

❓ The event's other fields: u32 0x7FFFFFFF and u32 128 after the three GUIDs; then a byte 2n + 1 for n parameters
before their GUIDs; the doppler scale as an f32 further on (100 by default, 175 on `wind`, 150 on `wheel`).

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
