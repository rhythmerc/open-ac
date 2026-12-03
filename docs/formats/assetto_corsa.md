# Assetto Corsa cars

Code: `src/openac/formats/ac/` (`acd.*`: the data pack; `kn5.*`: models; `kn5_model.*`: a model for the renderer;
`kn5_simplify.*`: a model brought to a triangle budget; `picture.*`; `ac_text.*`: INI and table files;
`instruments.*`). Checked on one car (a road car with a data pack, four detail levels and seven skins) and on the files
`tests/test_ac_formats.cpp` builds. All values are little endian.

## A car's folder

| Path | What it is | Used |
|---|---|---|
| `data/` or `data.acd` | the car's figures: `.ini`, `.lut`, `.rto` text files (below) | ✅ |
| `<name>.kn5`, `<name>_lod_b.kn5` ... | its model at each detail level (`data/lods.ini` names them) | ✅ |
| `collider.kn5` | the collision box | no |
| `skins/<skin>/` | a skin: pictures that replace the model's of the same name, `ui_skin.json`, `preview.jpg`, `livery.png` | ✅ |
| `ui/ui_car.json` | the menus' texts: name, brand, year, class, the claimed figures | ✅ |
| `extension/ext_config.ini` | a graphics extension's settings (`CarPaintMaterial`) | the paint's name |
| `sfx/*.bank`, `animations/`, `driver_base_pos.knh` | sounds, animations, the driver's pose | no |

## The data pack (`data.acd`)

The data folder's files one after another; a later layout starts with s32 -1111 and a word, then the same.

```
u32 n, then the file's name (n bytes)
u32 size, then size words of 4 bytes: a byte of the file each, in the word's lowest byte, plus the key's byte
     (the key repeated from its start for each file); the other 3 bytes 0
```

**The key** is the car's folder name in lower case, made into eight numbers, each kept to its lowest 8 bits and written
in decimal, joined by `-` (`arf_crv`: `227-13-132-1-246-59-74-119`). With `b[i]` the name's bytes and `n` their count:

1. the sum of every byte;
2. from 0, for i = 0, 2, 4 ... while i < n - 1: x = x b[i] - b[i + 1];
3. from 0, for i = 1, 4, 7 ... while i < n - 3: x = (x b[i]) / (b[i + 1] + 27), toward 0, then minus (27 + b[i - 1]);
4. from 131, minus each byte from b[1] on;
5. from 66, for i = 1, 5, 9 ... while i < n - 4: x = x (b[i] + 15)(b[i - 1] + 15) + 22;
6. from 101, minus b[i] for i = 0, 2, 4 ... while i < n - 2;
7. from 171, x modulo b[i] for i = 0, 2, 4 ... while i < n - 2;
8. from 171, for i = 0 .. n - 2: x = x / b[i], toward 0, then plus b[i + 1].

A pack moved to a folder of another name reads as noise; a reader can tell by a `car.ini` with bytes no text file has.

## Data files

INI files: `[SECTION]`, `KEY=VALUE`, `;` or `//` to the line's end a comment, values often followed by tabs. Tables
(`.lut`, `.rto`): `x|y` a line. The keys read so far:

| File | Keys | Meaning |
|---|---|---|
| `car.ini` | `[BASIC] TOTALMASS`; `[GRAPHICS] DRIVEREYES`; `[CONTROLS] STEER_RATIO` | kg with a 75 kg driver, without fuel; the driver's eyes (the model's frame, m); the steering wheel's turn over the front wheels' |
| `suspensions.ini` | `[BASIC] WHEELBASE`, `CG_LOCATION`; `[FRONT]`, `[REAR] TRACK` | m; the front's share of the weight (0..1) |
| `engine.ini` | `[HEADER] POWER_CURVE`; `[ENGINE_DATA] LIMITER`, `MINIMUM`; `[TURBO_n] MAX_BOOST`, `WASTEGATE`, `REFERENCE_RPM` | the torque table (rpm, N m); the rev limit, idle |
| `drivetrain.ini` | `[TRACTION] TYPE` (RWD, FWD, AWD, AWD2); `[AWD] FRONT_SHARE`; `[GEARS] COUNT`, `GEAR_n`, `GEAR_R`, `FINAL` | |
| `tyres.ini` | `[COMPOUND_DEFAULT] INDEX`; `[FRONT]` / `[REAR]` (`_n` for compound n) `WIDTH`, `RADIUS`, `RIM_RADIUS`, `DY_REF`, `NAME` | m |
| `aero.ini` | `[WING_n] CHORD`, `SPAN`, `ANGLE`, `LUT_AOA_CD`, `CD_GAIN` | a wing's drag: its table at its angle x chord x span x gain |
| `lods.ini` | `[LOD_n] FILE`, `IN`, `OUT` | the detail levels, nearest first |
| `lights.ini` | `[BRAKE_n] NAME` | the brake lamps' meshes |
| `digital_instruments.ini` | `[RPM_SERIE_n] PREFIX`, `START_INDEX`, `END_INDEX`, `RPM_START`, `RPM_END`; `[WATER_TEMP_n] PREFIX`, `START_TEMP`, `END_TEMP`, `LED_COUNT`; `[FUEL_n] OBJECT_NAME`, `FUEL_SWITCH`; `[ITEM_n] TYPE`, `PARENT`, `POSITION`, `SIZE`, `COLOR`, `ALIGN`, `UNITS` | the cabin's instruments ("Instruments") |

**Torque**: the table's value x (1 + boost); a turbo's boost reaches `MAX_BOOST` (never past `WASTEGATE` when it is set)
at `REFERENCE_RPM`, in proportion below it; turbos add. (The comments of the car checked's `engine.ini` state the same
rule: a boost of 2 gives three times the torque.)

## Models (`.kn5`)

```
"sc6969", u32 version (5 or 6; 6: one more u32)
u32 pictures, each: u32 in use, string name, u32 size, the file (DDS, PNG or JPEG)
u32 materials, each: string name, string shader (ksPerPixel, ksPerPixelReflection, ksPerPixelMultiMap,
     ksPerPixelNM, ksPerPixelNM_UVMult, ksWindscreen ...), u8 blend (0 opaque, 1 blended, 2 alpha to coverage),
     u8 alpha tested, u32 depth mode,
     u32 values, each: string name, f32 value, f32[2], f32[3], f32[4] (the value as 2, 3, 4 lanes)
     u32 slots, each: string slot (txDiffuse, txNormal, txMaps, txDetail ...), u32 register, string picture
the root node
```

Strings are a u32 count of bytes, then the bytes. A node:

```
u32 kind (1 transform, 2 mesh, 3 skinned mesh), string name, u32 children, u8 active
1: f32[16], row vectors (a point times the matrix; the place in 12..14), its parent's after it
2, 3: u8 casts shadows, u8 visible, u8 transparent
   3: u32 bones, each: string name, f32[16]
   u32 vertices, each: f32 position[3], normal[3], uv[2], tangent[3] (3: then f32 weights[4], f32 bone numbers[4])
   u32 indices, u16 each (triangles)
   u32 material, u32 layer, f32 lod in, f32 lod out
   2: f32 sphere[4] (center, radius), u8 renderable (3 has neither)
then its children
```

✔ Every byte of the car's four detail levels reads (505, 221, 195 and fewer meshes; no skinned mesh) and a stock car's
skinned meshes (its gear lever: two bones, 76-byte vertices). The frame is glTF's: +Y up, the car facing +Z, its left at +X (`WHEEL_LF` at +X, +Z; a right hand
drive car's steering wheel at -X), metres. The lower detail levels carry no pictures: they name the nearest level's.

Named nodes: `WHEEL_LF`, `WHEEL_RF`, `WHEEL_LR`, `WHEEL_RR` (the wheels' centers), `COCKPIT_HR` /
`COCKPIT_LR` (the cabin seen from inside / outside), `STEER_HR` / `STEER_LR` (the steering wheel under each: a transform
whose z axis is the column's, its place the wheel's center). Others on the car: `SUSP_*`, `DOOR_*`, `WIPER_*`, lamp
meshes.

✔ On the car checked: the nearest level has both cabins, `COCKPIT_LR` switched off (inactive: the game switches the
cabins by distance), the others `COCKPIT_LR` alone, switched on. Its `COCKPIT_HR` is 317,390 triangles, 30,743 of them
its steering wheel; the nearest level's `COCKPIT_LR` 7,563 and 437; the second level's 1,785 and 14. Both steering
wheels' nodes have the same matrix: their z axis 31° up from straight back once the cabin's turn is applied.

## Pictures

DDS: FourCC DXT1, DXT3, DXT5, ATI1 / BC4U, ATI2 / BC5U, DX10 with DXGI formats 70 .. 84; uncompressed 24 and 32 bit by
their masks. PNG, JPEG and TGA: `stb_image`. Only the largest level is read. ❓ BC7 (DXGI 98): not read; such a picture
is named in the reader's notes and its surfaces show white.

The car checked: 34 DDS (DXT5 20, DXT1 9, DXT3 1, uncompressed 4), 10 PNG, 5 JPEG, 68 MB.

## Instruments (`digital_instruments.ini`)

Nodes of the cabin's model that light up by the car's state, and texts written on a node's face
(`read_digital_instruments`, `readout_model`):

- **`[RPM_SERIE_n]`**: a bar of the nodes `PREFIX` + `START_INDEX` .. `END_INDEX`; of its k lamps (from 0), lamp k is
  shown from `RPM_START` + k (`RPM_END` - `RPM_START`) / count rpm on.
- **`[WATER_TEMP_n]`**: a bar of `LED_COUNT` nodes `PREFIX` + 0 ..; lamp k is shown from `START_TEMP` + k (`END_TEMP` -
  `START_TEMP`) / count degrees on.
- **`[FUEL_n]`**: together one bar; node `OBJECT_NAME` shown from `FUEL_SWITCH` litres in the tank on.
- **`[ITEM_n]`**: a text of `TYPE` `SPEED` (`UNITS` `KMH` or `MPH`, 3 places), `RPM` (5) or `GEAR` (`R`, `N`, `1` ..);
  other types are noted. Written on node `PARENT`'s face (its x–y plane, read from its -z side, the text along its -x),
  its middle height at `POSITION` in that node's frame, digits `SIZE` m high, `COLOR` (0..255) self-lit, aligned by
  `ALIGN` (`LEFT`, `CENTER`, `RIGHT`) to that place, each place as wide as the widest glyph.

✔ On the car checked: the bars name `TAG_RPM_0` .. `18` (`END_INDEX` 19 names one more than the model has),
`TAG_WATER_0` .. `32` (of 34) and the nine `TAG_FUEL_n`; its `[ITEM_0]` speed is centered on `DISPLAY_DATA`, 0.014 m
high, white.

Not read: `analog_instruments.ini` (needles; empty on the car checked), `digital_instruments.ini`'s `[LED_n]` and
`[DIGITAL_n]` sections (noted), the texts' `FONT`, `INTENSITY` and `VERSION`.
