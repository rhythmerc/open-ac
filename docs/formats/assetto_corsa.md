# Assetto Corsa cars and tracks

Code: `src/openac/formats/ac/` (`acd.*`: the data pack; `kn5.*`: models; `kn5_model.*`: a model for the renderer;
`kn5_simplify.*`: a model brought to a triangle budget; `picture.*`; `ac_text.*`: INI and table files;
`instruments.*`; `track.*`: a track's folder). Checked on one car (a road car with a data pack, four detail levels and seven skins) and on the files
`tests/test_ac_formats.cpp` builds. All values are little endian.

## A car's folder

| Path | What it is | Used |
|---|---|---|
| `data/` or `data.acd` | the car's figures: `.ini`, `.lut`, `.rto` text files (below) | ✅ |
| `<name>.kn5`, `<name>_lod_b.kn5` ... | its model at each detail level (`data/lods.ini` names them) | ✅ |
| `collider.kn5` | the collision hull against other cars: one mesh of a few dozen points | ✅ |
| `skins/<skin>/` | a skin: pictures that replace the model's of the same name, `ui_skin.json`, `preview.jpg`, `livery.png` | ✅ |
| `ui/ui_car.json` | the menus' texts: name, brand, year, class, the claimed figures | ✅ |
| `extension/ext_config.ini` | a graphics extension's settings (`CarPaintMaterial`) | the paint's name |
| `body_shadow.png`, `tyre_0_shadow.png` .. `tyre_3_shadow.png` | its ambient shadows (below) | ✅ |
| `sfx/*.bank`, `animations/`, `driver_base_pos.knh` | sounds (docs/formats/fmod_bank.md), animations, the driver's pose | no |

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
| `lods.ini` | `[LOD_n] FILE`, `IN`, `OUT` | the detail levels, nearest first, and the distances each is drawn at (m). Usually four: to 15, 45, 200 and 2000 m. The lower levels' files hold no pictures: their materials name the first one's. `[DRIVER_HR] DISTANCE_SWITCH` (28 of the install's 178 cars: 25 m, one 20): where the driver's model gives way to its `_B` level ([The driver](#the-driver)) |
| `lights.ini` | `[BRAKE_n]`, `[LIGHT_n]` `NAME`, `COLOR`, `OFF_COLOR`; `[HEADER] VERSION` | the lamps: their nodes and emissions ([Lamps](#lamps-lightsini)) |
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
skinned meshes (its gear lever: two bones, 76-byte vertices). A skinned mesh is drawn as its bones stand in the model:
each vertex the sum, by its weights, of it times its bone's matrix times the bone node's place (bone number -1, or a
weight of 0, takes no share). ✔ The stock Abarth 500's lever (`GEO_SHIFT_SUB0`, `SUB1`; bones `BONE_SHIFT_1`, `_2`)
and KTM X-Bow R's boot (`Guaina_Cambio`) land on their consoles; each bone's matrix is the inverse of its node's
place relative to the mesh's parent (the X-Bow's exactly; the Abarth's lever leans 1 to 2 cm from its bind). The frame is glTF's: +Y up, the car facing +Z, its left at +X (`WHEEL_LF` at +X, +Z; a right hand
drive car's steering wheel at -X), metres. The lower detail levels carry no pictures: they name the nearest level's.

Named nodes: `WHEEL_LF`, `WHEEL_RF`, `WHEEL_LR`, `WHEEL_RR` (the wheels' centers; under each the tire and rim,
`TYRE_xx` and `RIM_xx`, and an inactive `RIM_BLUR_xx`), `DISC_xx` and `SUSP_xx` at the same places (the brake
disc; the upright and caliper), `COCKPIT_HR` /
`COCKPIT_LR` (the cabin seen from inside / outside), `STEER_HR` / `STEER_LR` (the steering wheel under each: a transform
whose z axis is the column's, its place the wheel's center). Others on the car: `SUSP_*`, `DOOR_*`, `WIPER_*`, lamp
meshes.

✔ On the car checked: the nearest level has both cabins, `COCKPIT_LR` switched off (inactive: the game switches the
cabins by distance), the others `COCKPIT_LR` alone, switched on. Its `COCKPIT_HR` is 317,390 triangles, 30,743 of them
its steering wheel; the nearest level's `COCKPIT_LR` 7,563 and 437; the second level's 1,785 and 14. Both steering
wheels' nodes have the same matrix: their z axis 31° up from straight back once the cabin's turn is applied.
✔ On the Abarth 500 the steering wheel's z axis points the other way along the column (ahead and 27° down), so the
column's direction is taken pointing ahead. We turn the wheel about it by the steering input times `STEER_LOCK`
(degrees, center to full lock), a right turn taking its top to the right. Its `DRIVEREYES` (0.331, 1.191, -0.490) is
on the steering wheel's line (x 0.331), 0.24 m above its center and 0.47 m behind it: the model's frame.

## Materials

A material names its shader, numbers by name and pictures by slot (see "Models"). The renderer draws a material's
`txDiffuse` lit by the sun with `ksAmbient`, `ksDiffuse`, `ksSpecular`, `ksSpecularEXP` and `ksEmissive`, plus the
pictures below (`kn5_model`'s `MeshSurface`, `src/openac/render/surface.h`). The install's SDK editor ships a page per
shader (`system/shaders/html/<shader>/<shader>.html`) that lists its numbers and slots; it gives meanings only for
`ksAmbient`, `ksDiffuse` and `ksSpecular` ("light multiplier", 0 up). `ksEmissive` (a colour) is drawn as the
picture's own colour times it, added to the lit colour (our reading: a cabin's dial faces, ambient and diffuse 0 and
emissive 3.5 on the BMW M4, are its picture's markings lit; a flat colour would draw them blank).

**Ambient light.** ✔ It falls with the normal's height: times 0.75 + 0.25 n.y (all on what faces up, three quarters on a
wall, half on what faces down), in display space, the same for the six shaders measured.
✔ A car's own roof does not dim it: in closed cabins (BMW M4, Abarth 500, Porsche 911 GT3 R, GT86; Magione, `3_clear`,
sun angle -16) what the ambient light alone lights, roof linings and pillars, matches AC's with none of it taken away
(the M4's roof 9.1 against 9.3 of 255, its pillar 24.8 against 25.1), and is about 0.55 of AC's with it held to 0.55 there.

**Light.** ✔ AC with its post-processing off (`video.ini` `[POST_PROCESS]` `ENABLED=0`, the install's own setting)
lights in display space: a picture's values as stored, times the light (the weather's, see "Weather"), written out as
they come. Checked on the Nordschleife's grid at 10:00 with `3_clear` from the X-Bow's seat, every reflection left
out, patches 0 .. 255:

| Patch | AC | Display space | Linear light |
|---|---|---|---|
| road (`asph shad` under `groove`), in sun | 62, 56, 50 | 63, 58, 52 | 65, 62, 60 |
| guardrail (`grail-new`), in shade | 52, 53, 53 | 49, 52, 52 | 80, 82, 83 |
| concrete beside the curbs (`concrete`), in sun | 155, 133, 117 | 149, 135, 121 | 127, 119, 112 |
| curb, red (`curbs`), in sun | 137, 81, 71 | 124, 88, 80 | 113, 89, 85 |
| wall (`wall-t13`), in shade | 51, 47, 43 | 63, 58, 53 | 86, 80, 75 |

Lit in linear light (the pictures decoded, the result encoded), shaded surfaces come out several times too bright
and sunlit ones too dark. Magione's road from the X-Bow agrees. With post-processing on, its auto exposure and tone
curve change the whole picture. In linear light (`--lighting linear`) the same patches come closest to AC's with the
weather's sun times 1.56 and its ambient times 0.15 (the sky's and the fog's colours decoded): 12.5 levels from AC's
on average, against 20.7 with them as they are. (Two of the five patches are in shade, and 0.15 left
both too dark. ✔ 0.45 comes closest, fitted to whole views, but in the headset it made the
world overbright (v0.3.0), so open-ac keeps 0.15 and lights the cabins otherwise (docs/LIGHTING.md "Cabins"): fitted six each, against AC: levels of 255 apart

| Views | 0.15 | 0.30 | 0.45 | 0.60 | 0.80 | Display |
|---|---|---|---|---|---|---|
| Magione, `3_clear`, sun angle -16 | 12.0 | 10.8 | 9.8 | 9.0 | 8.3 | 4.5 |
| Magione, `3_clear`, 64 | 11.9 | 10.2 | 8.9 | 8.0 | 7.5 | 6.0 |
| Magione, `4_mid_clear`, -48 | 15.2 | 13.9 | 12.9 | 12.3 | 11.8 | 9.9 |
| Laguna Seca, `3_clear`, 32 | 15.1 | 13.8 | 12.7 | 11.8 | 10.8 | 7.1 |
| Magione, `7_heavy_clouds`, -16 | 14.4 | 11.2 | 12.6 | 15.0 | 18.1 | 10.4 |
| Imola, `6_mid_clouds`, 32 | 13.6 | 8.4 | 6.5 | 8.0 | 11.3 | 6.1 |
| Mean | 13.7 | 11.4 | 10.6 | 10.7 | 11.3 | 7.3 |

Under the sun more would come closer still (❓ there it may make up for the sun's own light, dim on what it lights);
without the sun, where the ambient light is all there is, 0.3 to 0.45 is right.) ❓ Two walls beside the car on its left, the Nordschleife's concrete above the
guardrail and Magione's pit wall, come out near white in ours and grey in AC's picture; not explained yet.

✔ On the stock track checked (Magione, 959 meshes), by shader: `ksPerPixel` 489 meshes, `ksPerPixelMultiMap` 136, `ksGrass`
77 (1.1 million of its 2 million triangles), `ksPerPixelNM` 71, `ksMultilayer` 57, `ksPerPixelAT` 25, `ksFlags` 24,
`ksTree` 22, `ksPerPixelReflection` 20, `ksMultilayer_fresnel_nm` 19, `ksMultilayer_objsp` 9, `ksPerPixelMultiMap_NMDetail`
7, `ksPerPixelAlpha` 3.

**`ksMultilayer`, `ksMultilayer_fresnel_nm`, `ksMultilayer_objsp`**: the ground, curbs, walls. Slots `txDiffuse`, `txMask`,
`txDetailR`, `txDetailG`, `txDetailB`, `txDetailA` (`_fresnel_nm`: and `txDetailNM`); numbers `multR`, `multG`, `multB`,
`multA`, `magicMult` (`ksMultilayer`: and `boh`; `_fresnel_nm`: and `fresnelC`, `fresnelEXP`, `fresnelMaxLevel`,
`tarmacSpecularMultiplier`, `detailNMMult`).

- ✔ `_fresnel_nm` shows no reflection of what is around. On the Nordschleife's and Magione's grids, the road, curbs and
  concrete drawn without one match AC's picture within a few levels of 255; with the share its numbers give
  (`fresnelC` + (1 - `fresnelC`) (1 - n.v)^`fresnelEXP`, at most `fresnelMaxLevel`; the Nordschleife's `asph shad`:
  0, 6, 1.5) times the details' alpha, the road comes out about 50 levels brighter and bluer. AC's picture is the same
  with its reflection map drawn every frame (`video.ini` `[CUBEMAP]` `FACES_PER_FRAME` 6) as with the install's 0.
- ✔ `_fresnel_nm`'s numbers weigh the sun's specular by the view, in place of `ksSpecular` (which changes nothing: 0 or
  0.08, the same picture): min(`fresnelC` + `tarmacSpecularMultiplier` (1 - n.v)^`fresnelEXP`, `fresnelMaxLevel`),
  with `ksSpecularEXP` its exponent. Measured in vanilla AC on flat lanes of our own (`tools/make-test-track.py`'s
  track with a lane a material), one number changed at a time, n.v 0.03 to 0.6. This is the glare of a road towards
  a low sun.
- ✔ `_fresnel_nm`'s `txDetailNM` is a normal map at the mesh's UVs, u times `detailNMMult`'s second lane and v times its
  third (the game's own materials hold it as a pair there, its first lane 0: Barcelona's `asph` 4.5, 80; Magione's
  `asphalt-shad` 40, 20; Imola's 30, 30). Its texels are a normal in the frame of the UVs: red towards -u, green
  towards +v, blue out of the surface (each lane 0 .. 255 as -1 .. 1). Measured in vanilla AC on the test track's
  `multilayer` layout (`tools/make-test-track.py`): lanes of a map whose four stripes lean 35 degrees each way along u
  and v, at 1 x 1, 2 x 8, 8 x 2 and 0 x 0; open-ac's lanes within 2 levels of 255 of AC's. A normal map left out reads
  as black: the normal (-1, -1, -1) in that frame (a lane without one: AC's 93, ours 92). The sun's shadows still fall
  by the mesh's own normal.
- ✔ `_fresnel_nm` draws a detail its material leaves out as black: a lane whose mask weighs only green, with no
  `txDetailG`, is black (0, 1, 1 in AC); with every weight on red and only `txDetailR` given it draws as with all four.
  (`ksMultilayer` and `_objsp` are still drawn layered only with all four details: not measured.)
- ✔ The ground's base pictures are nearly white: the grass's mean colour 239, 241, 227, the sand and grass's 224, 221,
  213 (the asphalt's and the curbs' are full pictures: grey 117, red and white). Drawn alone, the ground shows white.
- ✔ The mask's four channels add up to 1 over the UVs the meshes use (93 to 100 % of the points sampled on each of the
  seven materials): weights that pick the four details. The details hold the colour (grass, dirt, gravel, tarmac
  grain); their alpha is low on grass (mean 11 and 30 of 255) and higher on tarmac (53).
- ✔ These meshes' UVs run 0.003 to 0.16 units a metre (the asphalt 0.025, a large ground plane 0.003), and `multR` ..
  `multA` are 0.2 to 6. As UV multipliers the details would repeat every 50 m (the asphalt's grain) to 666 m; as
  multipliers of the position in metres, every 0.17 to 5 m.
- Drawn so: the base times the details weighed by the mask (the mask at the mesh's UVs; each detail at the model's
  x and z in metres times its multiplier), times `magicMult` (1.2 on the asphalt, which the detail darkens). ✔ The
  sun's specular is weighed by the details' alpha times the base's alpha times `magicMult` (the lanes: half an alpha,
  half the light; `magicMult` 2, twice). A multiplier of 0 (`multA` on four materials, where the alpha channel weighs
  little) is taken as 1 (❓).
- ✔ `ksMultilayer_objsp` (walls, far hills, Monza 1966's oval) is the same, with each detail at the mesh's UVs times a
  pair: `multR` .. `multA` hold the number 0 and their tiling along u and v in the value's 2-lane form (15, 80).
  Drawn as its base alone, such a mesh is white: Eiger Nordwand's far ground, and the oval.

**`ksPerPixelMultiMap`** (and `_NMDetail`, `_damage_dirt`, `_AT` ...): slots `txDiffuse`, `txNormal`, `txMaps`, `txDetail`
(`_NMDetail`: and `txNormalDetail`); numbers `fresnelC`, `fresnelEXP`, `fresnelMaxLevel`, `isAdditive`, `useDetail`,
`detailUVMultiplier`, `shadowBiasMult` and more.

- ✔ On the track's four materials with `useDetail` 1, the UVs times `detailUVMultiplier` repeat the detail every 0.6 to
  1.8 m (the gravel traps: a base of mean colour 219, 218, 211 and a gravel detail). Cars use it too: a car paint's
  `metal_detail` (nearly white, 20 times), a carbon part's weave over a black base.
- ❓ Drawn so: with `useDetail` 1, `txDetail` at the UVs times `detailUVMultiplier` (0 taken as 1), weighed by the base
  picture's alpha: where it is 1 the base alone, where it is 0 the base times the detail and the sun's specular times
  the detail's alpha (with x the base's alpha and y the detail's, the specular's weight x²(y - 1)² - xy(y - 1) + y).
  `txMaps` at the UVs: red times the sun's specular, green times its exponent, blue the reflection's weight (in place
  of the base picture's alpha). ✔ The X-Bow's carbon (`Material_CAR_susp_carbon`: `ksSpecular` 1, `ksSpecularEXP` 20,
  a base of alpha about 0, the `MAT_Carbon` detail's alpha 0.27 on average, `txMaps` white) shows its weave with a
  soft sheen, as in AC's picture; with the specular whole it shows a white glare AC's picture does not have.

**`*_emissive`** (Custom Shaders Patch's `ksPerPixelMultiMap_emissive`, `_AT_emissive`, `_NMDetail_emissive`; not in the
install's own shaders): the shader they copy with a `txEmissive` slot and numbers `emChannelsMode`, `emSkipDiffuseMap`,
`emAlphaFromDiffuse`, `emMirrorDir`, `emMirrorOffset`, `emMirrorChannel3As4` (and `2As5`, `1As6`), `ksEmissive1` .. `6`.
Their documentation (CSP's shader pages, `acc-shaders/docs/ksPerPixelMultiMap_emissive.md`, and the wiki's "Cars –
Multichannel emissives"): the emission is `ksEmissive` times `txDiffuse` times `txEmissive` (a mask, or a colour);
`emSkipDiffuseMap` 1 leaves `txDiffuse` out; `emChannelsMode` 1 takes `txEmissive`'s red as `ksEmissive`'s mask and
green, blue and alpha as `ksEmissive1` .. `3`'s.
- ✔ The Shutoko Revival Project draws 717 materials with them, all `emChannelsMode` 0, 7 with `emSkipDiffuseMap` 1; its
  `ksEmissive` goes up to 40 on tunnel walls and 350 on a lamp, masked to the lamps and windows. Drawn without the mask,
  Heiwajima PA's building and kerbs are white; with it, as their pictures (`kn5_model`'s `MeshSurface::emissive`).
- ❓ Not drawn: `ksEmissive1` .. `6` (the green, blue and alpha masks and the mirrored channels) and
  `emAlphaFromDiffuse` (by default these shaders take their alpha from `txNormal`). The track's `ext_config.ini`
  (`[MATERIAL_ADJUSTMENT_n]`, which turns emission on and off with the sun) is not read.

**`ksGrass`** (the blades over the ground): slots `txDiffuse`, `txVariation`; numbers `scale`, `gain`, `boh`; alpha
tested. ✔ Drawn as its base times 1 + `gain` (v - 0.5), v the `txVariation` colour at the world's x and z in metres
times the pair `scale` (in the 2-lane form: 0.005, 0.005); measured with four greys and three gains, within 1 %.
✔ On Magione: strips about 0.9 m wide and 0.14 m tall leaning 50 to 60
degrees, each a pair of triangles facing each way with the same normals, pointing straight up (1,127,278 triangles in
77 meshes, drawn to 90 m); seen from either side, a strip is lit as the ground under it.
✔ The stock tracks' share of all their triangles (every model of the track's folder; 2026-12-13): Magione 47 %, Monza
1966 50 %, Zandvoort 47 %, Mugello 39 %, Imola 39 %, Nürburgring 36 %, Silverstone 1967 34 %, Nordschleife 33 %,
Silverstone 33 %, Spa 32 %, Monza 31 %, Vallelunga 29 %, Barcelona 26 %, Red Bull Ring 25 %, Brands Hatch 23 %,
Highlands 10 %, the drift track 73 %. Its materials are grass (`grass_BB`, `bbgrass`, `grassbb` ...) or bushes
(`bushes` at Barcelona, Brands Hatch and Highlands, `BUSHES` at the Red Bull Ring, `bb-bush` at Zandvoort). Black Cat
County and Laguna Seca draw their grass cards with `ksPerPixelAT` instead; Trento-Bondone and the drag strip have none.
The settings' Grass and Bushes leaves every `ksGrass` mesh out (docs/PAUSE.md).

**`ksTree`**: ✔ the sun lights it whatever stands between (cards in the shade of a wall are as bright as in the sun;
`ksPerPixelAT` and `ksGrass` ones go dark), by its normals as any other material.

**Faces.** A triangle is seen from its front only: its corners counter-clockwise as seen. A surface meant to be seen
from both sides is two triangles in the same place, one facing each way. ✔ On Magione: nearly every grass and tree
card (563,568 and 18,754 such pairs, the pair's normals the same); on the stock Abarth: 3,255 pairs in the
dashboard's plastic and more in the cabin and the body. Drawn from both sides, each pair would fight over the same
depth. No mesh of the stock Abarth, Magione, Imola or Drift sits under a mirrored frame (a determinant below
0, which would turn its triangles' winding); one that does is turned back when read.

**Shadows.** A mesh node's "casts shadows" byte (see "Models") decides whether it is drawn into the sun's shadow maps.
✔ On the track checked 730 of 959 meshes cast shadows; 74 of the 77 grass meshes and most ground meshes do not.

**Glass and reflections** (✔ checked on the stock Abarth 500):
- Any material other than the ground's (`ksMultilayer_fresnel_nm`) with `fresnelC` or `fresnelMaxLevel` above 0
  (`ksPerPixelReflection`'s glass, paint, chrome and mirrors) reflects the reflection map, its share `fresnelC` + (1 -
  `fresnelC`) (1 - n.v)^`fresnelEXP`, at most `fresnelMaxLevel`; on an opaque mesh times its picture's alpha
  (`ksPerPixelMultiMap`: its `txMaps` blue), on a blended one at full share. ❓ Read so: `fresnelC` is the least
  share and `fresnelMaxLevel` caps only its rise. Of the stock cars'
  9,426 materials with these numbers, 77 have `fresnelC` above 0 and `fresnelMaxLevel` 0, among them the Abarth's
  mirror glass (`GLOBAL_Specchio`, 0.1) and its chrome rims (`INT_Bianco_REF`, 0.3), which AC's picture shows
  reflecting; read as a cap of 0 they would not. The
  Abarth's outer glass (`CAR_Vetro`): `fresnelC` 0.1, `fresnelEXP` 2.8, `fresnelMaxLevel` 0.6, a dark green picture
  (mean 2, 19, 11) at alpha 0.55.
- ✔ How sharp the reflection is follows the material's gloss. Measured in vanilla AC (`[CUBEMAP]` `SIZE` 512,
  `FACES_PER_FRAME` 6) on flat lanes of our own (`ksPerPixelMultiMap`, `fresnelC` and `fresnelMaxLevel` 1, `txMaps`
  white) facing a wall of stripes 0.6 degrees wide: at `ksSpecularEXP` 300 and 500 the stripes show sharp, at 150 and
  200 soft, at 100 faint, at 75 and below only their mean colour, smeared; `txMaps` green 0 or 128 blurs a lane of 20
  further; `ksPerPixelReflection` at 20 blurs as much. Read so: the map's level whose texel spans about 90 / n
  degrees, n the exponent times `txMaps` green; drawn so, the lanes step as AC's do. The tracks' shiny surfaces have
  low exponents (Highlands' cobbles `pave` 20, its asphalt `Road` 15), so they show a soft tint of what is around them,
  never a mirror image; a car's glass (`CAR_Vetro` 550) stays sharp.
- ✔ On a track's `ksPerPixelMultiMap` (`fresnelC` 0.3, `fresnelMaxLevel` 0.3, a grey base) the reflection's weight is
  `txMaps` blue, in proportion (64, 128, 192: 24, 48 and 78 % of white's); its red and green, and the base picture's
  alpha (0, 0.5 or 1), do not weigh it.
- ✔ With `isAdditive` 0 a track's `ksPerPixelMultiMap` mixes towards the reflection instead of adding it: lanes of
  `fresnelC` 0.5 show the sky's colour where the added ones go white. ❓ Not drawn so yet: many cars' materials have
  `isAdditive` 0 (the Abarth's rims and lamp glass), not measured.
- ✔ With the install's `FACES_PER_FRAME` 0 (the map drawn once, as the session starts) a track's materials reflect the
  sky alone: a lane that is a full mirror shows no trace of a wall 25 m high standing in its reflection. With 6 the
  wall shows, blurred by the lane's gloss.
- ✔ `ksPerPixelMultiMapSimpleRefl` (the houses of Highlands) mirrors the sky alone, whatever `FACES_PER_FRAME`: the same house from
  the same camera with 0 and with 6, its windows 0.0 to 0.1 levels apart, while the barriers and cobbles beside it
  (`ksPerPixelMultiMap` and its kin) change. `ksPerPixelSimpleRefl` does too (the glass of Zandvoort's pit tower: 0.2 to 0.3
  apart, the pit wall's glass beside it 10). Drawn so (`MeshSurface::mirrors_sky`): the house's ground-floor windows came to
  within 7 levels of AC's, from 13 to 31 under it.
- ✔ That sky ends under the horizon: an upright pane mirrors, at each of its pixels, the height that pixel is seen at, and the
  tower's, photographed from six heights, falls in a straight line from the horizon's colour to nothing at 8 degrees below it
  (`1 + y / 0.14` of a ray going `y` up), alike under `3_clear` and `7_heavy_clouds`. Its clouds are not in it.
  ❓ The tower's panes (`isAdditive` 0) come out near AC's where they mirror (62, 74, 102 at 8 degrees up under `3_clear`, ours
  71, 83, 97) but not the same way: AC's pane is lighter itself (31, 29, 29 where it mirrors nothing, ours 5, 6, 7) and
  mirrors less.
- `ksWindscreen` (`INT_Vetro`, the windscreen seen from inside): blended (blend 1), its alpha-tested byte 0, `ksAlphaRef`
  0.5. Its picture is light grey (mean 191) and mostly faint: 56 % of it at alpha 0.1 or less, 35 % from 0.1 to 0.5,
  8 % above (the dark border band). ❓ Read so: a blended material's `ksAlphaRef` above 0 cuts its pixels at or
  below it, so only the band shows, as in AC's picture; drawn whole, the windscreen lays a grey veil over the view.
- ✔ An alpha-tested material's `ksAlphaRef` above 0 is its threshold. The Nordschleife's guardrail (`grail-new`,
  `ksPerPixelMultiMap_AT`, 0.075) has 91 % of its picture's alpha between 0.1 and 0.5 and none above: it stands in
  AC's picture, and cut at 0.5 it would not be there. Of the stock content's 1,658 alpha-tested materials, 1,441 have
  0, taken as 0.5 (❓), and 216 another value.
- ✔ In vanilla AC (MSAA 4x) what is seen of an alpha-tested `ksPerPixelAT` mesh does not depend on `ksAlphaRef` (0,
  0.001 and 0.3 draw the same): a pixel covers about (a - 1/16) 16/15 of its samples, none up to alpha 0.08 (lanes of
  one alpha each, 8 to 255). We keep the threshold, sharpened to a pixel, for its crisper leaves and fences, but draw
  nothing fainter than 1/8: Monza 1966's `tree_shadow` (alpha at most 31 of 255, `ksAlphaRef` 0.001) is there to cast
  a tree's shadow, and drawn at its threshold shows a dark box. The shadow keeps the material's threshold.
- A model's front faces wind counter-clockwise in the renderer's frame. Blended meshes are drawn from their front only:
  from the driver's seat, the outer glass's backs (alpha 0.55, dark) would darken the whole view, which AC's picture
  does not; drawn from the back too (clockwise taken as front), Magione's blended road overlays vanish.

**Broken glass.** A car's glass that can break has a broken copy under a null named `DAMAGE_GLASS_CENTER_n`,
`_FRONT_n`, `_REAR_n`, `_LEFT_n` or `_RIGHT_n` (the SDK's car pipeline), material `ksBrokenGlass`, shown once the glass
breaks. ✔ Of the stock cars' 496 `ksBrokenGlass` meshes, 493 sit under such a null, nearly all of them inactive; the
KTM X-Bow R's `DAMAGE_GLASS_LEFT_1` is active, its copy of the left mirror's glass over the mirror. The rest are
the BMW M3 E92's doors' slivers of two triangles. Nothing breaks the glass here, so what is under these nulls is left
out.

**Mirrors** (`data/mirrors.ini`): sections `MIRROR_0`, `MIRROR_1`, ... each with `NAME`, a mesh node's name (a
`_SUBn` part's). ✔ The stock cars: 178 files, 452 names, all found among their meshes on the cars checked
(Abarth 500, Porsche 911 GT3 R 2016, Tatuus FA01, KTM X-Bow R); some files start at `MIRROR_1`; two (the Lotus Evora
S's) give one mirror `INTENSITY=5`, which is not read. The SDK's car pipeline: every mirror's UVs are laid on one
picture 4:1, mirrored, its middle for the mirror inside and its sides for the left (on the picture's right half) and
the right. ✔ The stock mirrors' v runs from -1 to 0 (the picture repeated), u within 0 to 1. The game's settings
(`system/cfg/assetto_corsa.ini`): `[MIRRORS]` `FOV=10`, `FAR_PLANE=400`; `cfg/video.ini` `[MIRROR]` `SIZE=512`. ✔ In
AC's picture (the Abarth at Magione's grid, from the driver's seat) the mirrors show the track behind and not the car
itself: drawn as a view from the driver's eyes straight back, 10 degrees high and four times as wide, the picture
lands in the mirrors as AC's does (the start gantry's place and size, the pit wall in the left mirror).
✔ The mirrors' glass is not aimed as a driver would set it: the Abarth's inside mirror faces straight back (its plane's
normal within 4 degrees of the car's back), its left one 17 degrees in from straight back, which reflected from the
driver's eyes shows the car's own door. A mesh may hold more than one mirror: the X-Bow's `car_mesh_SUB5` is both.

## Pictures

DDS: FourCC DXT1, DXT3, DXT5, ATI1 / BC4U, ATI2 / BC5U, DX10 with DXGI formats 70 .. 84; uncompressed 8, 16, 24 and 32 bit by
their masks, a luminance picture (pixel format flag 0x20000: its one lane in the red mask) as gray. Cars' inner
windscreens are 16-bit luminance and alpha (the Abarth 500's `INTERNAL_Glass.dds`: masks 0xFF and 0xFF00). PNG, JPEG and TGA: `stb_image`. Only the largest level is read. ❓ BC7 (DXGI 98): not read; such a picture
is named in the reader's notes and its surfaces show white.

The car checked: 34 DDS (DXT5 20, DXT1 9, DXT3 1, uncompressed 4), 10 PNG, 5 JPEG, 68 MB.

## The driver

The game's drivers are models of their own in `content/driver` (`driver.kn5`, `driver_no_HANS.kn5`, `driver_60.kn5`,
`driver_70.kn5`, `driver_80.kn5`, each with a `_B` level, and others). A car's `driver3d.ini` (in its data) names its
driver in `[MODEL] NAME`, without the extension: of the 178 of the install's 180 cars that have one, 82 `driver_no_HANS`, 47 `driver`, 25
`driver_80`, 13 `driver_60`, 11 `driver_70`.

✔ `driver_no_HANS.kn5`: 71 nodes, about 6,900 vertices in 8 meshes, 17 pictures (14 MB as stored). The suit and the gloves
are skinned meshes (21 and 36 bones), the helmet, its visor and the face plain meshes under the head's bone. The bones are
transform nodes named `DRIVER:RIG_*` (`RIG_Center`, `RIG_Hips`, `RIG_Head`, `RIG_HAND_L`, the fingers' `HAND_*`) under
`DRIVER:DRIVER`. Its `_B` level (65 nodes, no pictures: they are the first level's) is rigid pieces hung on the same
bones.

A car's `driver_base_pos.knh` beside its models poses the driver in that car: a tree of nodes, depth first, each

```
string name, f32[16] matrix (row vectors, as a kn5 transform's), u32 children, then its children
```

(the Miata's: 6,019 bytes, `SCENE_ROOT` > `MODEL: steer.fbx` > `FBX: steer.fbx` > `DRIVER:DRIVER` > the same bones as the
model). ✔ Each of the driver model's transform nodes given the pose's matrix of the same name, the model's meshes built as
usual (a skinned vertex through its bones' nodes) sit the driver in the seat with their hands on the wheel at its
center: the Ferrari F2004's, seen beside it on the grid. `driver3d.ini` [MODEL] POSITION (the Miata's 0, 0, 0.5) is not
needed for that, and not applied. Its `[HIDE_OBJECT_n] NAME`s are the head's meshes (`DRIVER:HELMET`,
`DRIVER:GEO_Driver_FACE`; `driver_60`'s `HELMET_69_SUB0` and `_SUB1`), as many cars hide them: the car's own driver's
view, from inside the helmet. Its `[SHIFT_ANIMATION]` moves the arm to the lever; not read.

The car's `animations/steer.ksanim` turns the steering wheel and moves the driver with it (`[STEER_ANIMATION]` LOCK: the
wheel's turn, degrees, across its frames). A `.ksanim`:

```
u32 version (1 or 2), u32 nodes, each: string name, u32 frames, then a frame each:
  1: f32[16], a matrix as a kn5 transform's
  2: f32 rotation[4] (a quaternion: x, y, z, w), place[3], scale[3]
```

✔ All 170 of the install's cars that have one (145 of version 2, 25 of version 1) read to their last byte, and move
the driver's bones. A version 2 frame's matrix for row vectors is the quaternion's rotation turned over (its rows the
rotated axes), each row times its axis's scale, and the place in 12..14. ✔ The pose file is its middle frame (50 of 100):
the Ferrari F2004's and the Abarth 500's bones match it to 0.0001; the BMW 1M's to within 0.02 at the right arm and a
few fingers. The Mazda 787B's pose file holds only `DRIVER:DRIVER`, no bones: its driver, unposed, stood through the
roof, and the steering's middle frame seats it. With the pose file when it has the bones, else that frame, the
driver's head lies inside the car's model in 177 of the 178 cars with a driver; the 1957 Maserati 250F's stands above
its low body, as it should.

## Instruments (`analog_instruments.ini`, `digital_instruments.ini`)

Needles (`read_analog_instruments`): each section names a node, `OBJECT_NAME` (an `ARROW_` null under `COCKPIT_HR`,
its z axis pointing ahead), turned about its own z axis by `ZERO` + `STEP` x (value - `MIN_VALUE`) degrees, the value
held at `MIN_VALUE` and above; with `LUT` (inline `(value=degrees|...)`, or a `.lut` of the car's data) by the table
instead. A positive angle turns it clockwise as the driver sees it. `[RPM_INDICATOR]` follows the engine's rpm,
`[SPEED_INDICATOR]` the speed in km/h, `[TURBO_INDICATOR]` the boost in bar, `[FUEL_INDICATOR]` the fuel in litres,
`[WATER_TEMP]` the water's temperature; `[PLACE_HOLDER_n]` sections (gauges the game does not drive) stay at their
`MIN_VALUE`. `OBJECT_NAME_MAX` is a second needle at the highest rpm reached. An empty `OBJECT_NAME` (58 stock
cars' rpm or speed needles, the Abarth 500's both) names the node by the SDK guide's convention: `ARROW_RPM`,
`ARROW_SPEED`, `ARROW_TURBO`, `ARROW_FUEL`, `ARROW_WATER_TEMP`.

✔ Over the stock cars' files: 545 sections name a node, 130 a `LUT`. The water gauge's table and its `STEP` agree (one
car: `MIN_VALUE` 50, `STEP` 2.2375, `LUT` 50=3, 90=91, 130=179). On the BMW M4 at 74.5 km/h and 6905 rpm, the
speedometer and rev counter point at 74 and 6.9 on their dials.


Nodes of the cabin's model that light up by the car's state, and texts written on a node's face
(`read_digital_instruments`, `readout_model`):

- **`[RPM_SERIE_n]`**: a bar of the nodes `PREFIX` + `START_INDEX` .. `END_INDEX`; of its k lamps (from 0), lamp k is
  shown from `RPM_START` + k (`RPM_END` - `RPM_START`) / count rpm on.
- **`[WATER_TEMP_n]`**: a bar of `LED_COUNT` nodes `PREFIX` + 0 ..; lamp k is shown from `START_TEMP` + k (`END_TEMP` -
  `START_TEMP`) / count degrees on.
- **`[FUEL_n]`**: together one bar; node `OBJECT_NAME` shown from `FUEL_SWITCH` litres in the tank on.
- **`[LED_n]`**: node `OBJECT_NAME` shown from `RPM_SWITCH` rpm on, its material's emissive `EMISSIVE` (a colour) and
  diffuse `DIFFUSE` while lit; from `BLINK_SWITCH` rpm on it blinks `BLINK_HZ` times a second (0: not). Over the
  stock cars' 540 sections, every one has all six keys; `BLINK_SWITCH` is above `RPM_SWITCH` in 523.
- **`[ITEM_n]`**: a text of `TYPE` `SPEED` (`UNITS` `KMH` or `MPH`, 3 places), `RPM` (5), `GEAR` (`R`, `N`, `1` ..),
  `FUEL` (the litres with `DECIMALS` places after the point, 3 before at most, between `PREFIX` and `POSTFIX`) or
  `PLACE_HOLDER` (its `TEXT`, fixed); other types are noted. Written on node `PARENT`'s face (its x–y plane, read from
  its -z side, the text along its -x) in the font `FONT`, the font's line `SIZE` m high, standing on `POSITION` in that
  node's frame (the line's bottom there), `COLOR` (0..255) self-lit, starting at, centered on or ending at that place
  as `ALIGN` says (`LEFT`, `CENTER`, `RIGHT`; `LEFT` when not given).

Fonts (`read_readout_font`): `content/fonts/<FONT>.txt` and a picture of the same name (`.png`; three are `.bmp`).
The picture is one row of characters, white on black (alpha 255 throughout); the text file holds one number per
character from the space to `~` (95; one font has 96), each the share of the picture's width where that character
starts, the next number where it ends. A character is drawn as wide as its share of the picture, the picture's height
being the line's `SIZE`; the ink is where the picture is bright. On `e92_big` (4096 x 64) the digits fill rows 8 to 42
of 64 and are 28 pixels wide. The stock cars use 33 fonts, all present; in each, the ten digits are one width (one
font's differ by a pixel). A font the game lacks: open-ac draws its own UI font instead.

✔ Checked against the game's cabin view at rest (the Tatuus FA1's wheel display, the BMW M4's cluster): with the line
`SIZE` high standing on `POSITION` and the text's width from the font, the gear, rpm, speed and fuel texts fall where
the game draws them, within 2 pixels at about 2000 pixels a metre. On the Tatuus, `GEAR` (`SIZE` 0.025, at y 0.05)
and `RPM` (0.015, at y 0.0485) differ in their tops by 0.0103 m, as measured. The fuel's text is `30.0L` there
(`DECIMALS` 1, `POSTFIX` L).

✔ On the car checked: the bars name `TAG_RPM_0` .. `18` (`END_INDEX` 19 names one more than the model has),
`TAG_WATER_0` .. `32` (of 34) and the nine `TAG_FUEL_n`; its `[ITEM_0]` speed is centered on `DISPLAY_DATA`, 0.014 m
high, white.

A readout whose node is under `STEER_HR`, and any lamp or needle there, turns with the steering wheel.

In open-ac the fuel gauges read the tank as `car.ini` `[FUEL] FUEL` fills it (none is used yet) and the water gauges
90 °C: the physics has no temperatures.

Not read: `analog_instruments.ini`'s `USE_BAR` and `REFRESH`, `digital_instruments.ini`'s `[DIGITAL_n]` sections
(noted), the texts' `INTENSITY` and `VERSION`; items of the other types (`CLOCK`, `AMBIENT_TEMP`, lap times,
pressures, ...).

## Lamps (`lights.ini`)

Each `[BRAKE_n]` (a brake lamp) and `[LIGHT_n]` (a lamp lit with the car's lights) names a node in `NAME`: a mesh, or a
node over meshes, all of which it lights. `COLOR` is the emission it is given while lit (in place of its material's
`ksEmissive`, so times its picture's colour as that is): large numbers, 35 to 350 for brake lamps in the install's
cars, since they show through AC's tone curve. A file with `[HEADER] VERSION=2` (or more) also gives a brake lamp an
`OFF_COLOR`, its emission while the lights are on and the brake is not; with both, the brighter of the two. Unlit, a
mesh keeps its material's own emission. `[LIGHT_ANIMATION_n]` sections (a pop-up headlamp's `.ksanim`) are not lamps.
(How the two colours combine is as Content Manager's showroom reads the file, `AcTools.Render/Data/CarData.cs` and
`Kn5Specific/Utils/CarLight.cs`.)

open-ac lights the brake lamps while the pedal is past 2% (`Drive::kBrakeLit`, not measured in AC) and an AI driver's
while it brakes past the same; the lights are on while the sun is below 3 degrees (`docs/LIGHTING.md`). A lamp's meshes
in another car's lower levels, whose meshes of one material are joined into one, are joined only with the others that
the same lamps light.

## Ambient shadows (`body_shadow.png`, `tyre_n_shadow.png`)

The shade a car casts on the ground whatever the light, drawn under it by day and night alike. Gray pictures (the
install's: 512 x 512 for the body, 64 x 64 for a tyre, full alpha): their red is the shade's strength, 0 at the edges
and at most 180 under the Miata.

- The body's is a quad flat under the car, `WIDTH` by `LENGTH` metres each way from its middle (`data/ambient_shadows.ini`,
  `[SETTINGS]`; 1 when not given; the Miata 1.0 by 2.8). The picture's left is at the car's -x, its top at its +z (its
  front).
- `tyre_0` .. `tyre_3` (LF, RF, LR, RR): each a quad 0.3 m each way from its wheel's middle, turned with its steering.

Those places are Content Manager's showroom's (`Kn5RenderableCar.AmbientShadows.cs`, `Kn5RenderableCar.Wheels.cs`,
`AmbientShadow.cs`, `Data/CarData.cs`), whose baked pictures AC draws as its own; its shader draws them black with the
red as alpha. Not yet measured in AC: their strength (CM's is a setting), whether AC weakens them where the sun's shadow
already falls (CM's Kunos-like shader does: by the shadow times the sun's brightness), and their height over the
ground. ❓ open-ac lays them on the track's ground under the wheels (a plane through the ground straight down from each
wheel's middle), 2 cm over it, at full strength.

## Tracks

✔ Checked on stock tracks. A track's folder (`content/tracks/<name>`) holds its models and a `data` folder; a track
with layouts has one subfolder per layout, each with its own `data`, and a `models_<layout>.ini` beside them.
- `models.ini` / `models_<layout>.ini`: `[MODEL_n]` sections, `FILE` (a `.kn5` in the track's folder), `POSITION`
  and `ROTATION` (x,y,z). A track without one is the single `<name>.kn5`. (magione: `magione.kn5` and `100.kn5`.)
- Places are transform nodes in the models: `AC_START_n` (grid spots), `AC_PIT_n` (pit boxes), `AC_HOTLAP_START_n`,
  `AC_TIME_n_L` / `_R` (timing lines). A node's +Z is the way a car faces there (not a
  timing line's).
- ✔ A place may stand well over the ground: Brands Hatch's `AC_PIT_0` 1.9 m over its pit box's floor (the game's
  car rests there at y -9.28, the node at -7.38: its shared memory in a practice started in the pits, measured
  2026-12-14), Eiger's places 2 to 5.5 m over the road, Black Cat County's pit boxes 4.9 to 7.7 m over its pit
  lane. open-ac puts a car on the first ground found down from 3 m over the place to 20 m under it. A layout may name
  pit boxes with no ground under them at all (Eiger's `short`: no physical mesh under its 12 pit boxes); open-ac then
  starts at the nearest grid spot or pit box that has ground.
- ✔ A timing line is crossed the way that has `_L` on the left: so on all 114 lines of the install's layouts, against their
  AI lines. The nodes' +Z may face back along the road (Monza's and Black Cat County's start) or across it (Vallelunga,
  Mugello).
- ✔ Timing lines: `AC_TIME_0` is the start and finish, 3 m along the AI line from its first point (five stock
  circuits checked). `AC_TIME_1`, `AC_TIME_2` are splits in lap order: Spa's at 0.326 and 0.725 of the lap, Monza's at
  0.369 and 0.674, Magione's one at 0.525. Of 15 stock tracks, 12 have three lines, Magione and Zandvoort two, and
  Trento-Bondone (a hill climb) one. The two ends stand 26 to 58 m apart (the same five). Monza also has an
  `AC_TIME_ATTACK_0` (not read).

**`data/camera_facing.ini`** (❓ not drawn yet): `[CAMERA_FACING_n]` `SURFACE` a mesh's name, `ELEMENTS` how many,
`SIZE` in metres, `TEXTURE` with its `TEXTURE_ROWS` and `TEXTURE_COLUMNS`, `SHADED`, `DIFFUSE`, `AMBIENT`: spectators
scattered over a hidden mesh, turned to the camera (Monza 1966: 1,500).

**`data/lighting.ini`**: `[LIGHTING]` `SUN_PITCH_ANGLE` and `SUN_HEADING_ANGLE`, in degrees (`track_sun`).

- ✔ Without the file the sun is that of pitch 45, heading 0 (Eiger Nordwand, within 0.2 degrees at sun angles -16, 0
  and 48).
- ✔ 19 of the install's 21 tracks have one, in each layout's `data/` folder (38 files): these two keys only. Pitch 5 to
  40, one track's -25; heading -150 to 300.
- The race's time of day is `race.ini` `[LIGHTING]` `SUN_ANGLE`: 16 degrees an hour, 0 at 13:00 (-80 at 8:00, 80 at
  18:00). ✔ AC holds it at 80: at 90 and 100 its sun stands where it does at 80 (Magione).
- ❓ Read so, from where AC draws the sun: the 13:00 sun leans the pitch from overhead towards the heading; the sun's
  angle turns it about the horizontal line along the heading (the day's path), the morning on one side, the evening on
  the other. In the renderer's frame, with pitch p, heading h and sun angle a, the way to the sun is
  (cos h x + sin h z, y, -sin h x + cos h z) for x = -sin a cos p, y = cos a cos p, z = sin p: the heading turns
  from +Z towards +X. At `SUN_ANGLE` 80 AC's sun is in view at three grids, from its place on screen and open-ac's
  camera there:

  | Track | Pitch | Heading | AC's sun: heading, height | This reading |
  |---|---|---|---|---|
  | Magione | 35 | 240 | 184.5, 8.2 | 185.4, 8.2 |
  | Monza | 40 | -150 | 161.3, 8.8 | 160.4, 7.6 |
  | Nürburgring GP | 25 | 45 | 344.2, 11.3 (the disc partly hidden) | 340.3, 9.1 |

  At Magione at 8:00, 10:00, 13:00, 15:00 and 18:00 open-ac's picture under this sun is closer to AC's (each picture's
  cells' log brightness) than under a sun whose path runs overhead and whose pitch only turns it.
- A pitch of 0 or less is read the same way (Red Bull Ring's -25: the 13:00 sun leans away from the heading); not
  checked against AC.

**`ai/fast_lane.ai`** (in the layout's folder for a track with layouts): the line around the lap. u32 version (7),
u32 points, two u32 (0 and 0 on Magione); then each point 20 bytes: f32 x, y, z (the track's frame), f32 its distance
along the line from the first point (metres), u32 its number. Then u32 the points again and each point's 18 f32
(not read), then more data (not read).
- ✔ Each point's 18: the 1st a speed in m/s, the 4th the g across, the 5th the bend's radius in m (large on straights): the
  1st² / the 5th is the 4th in bends (the median ratio 0.99 to 1.00 on Magione, Spa and Brands Hatch Indy). The 13th is the
  distance to the next point, the 14th .. 16th a unit vector along the line.
- The 8th is the road's camber and the 9th its side (1 or -1; their product the signed camber), as AssettoServer reads them
  (docs/formats/traffic.md); not checked.
- By their ranges: the 2nd and 3rd the throttle and the brake (0 .. 1); the 6th and 7th the road's width either side (their
  sum 10 to 14 m on those tracks for most of the lap). ✔ The 6th is the left, the 7th the right: the surfaces that are valid
  track end 0.2 to 0.9 m from there on average on Magione, Spa, Brands Hatch Indy and Imola (farther out where there are
  curbs), and 4.6 to 5.6 m from the other way round.
- ✔ The widths can leave road out: Monza 1966's start straight is one physical mesh 23.9 m to the right of the line where the
  7th says 8.4 m (the pit lane, its own surface, past it). docs/RACE.md "The road's width".
- The speeds and pedals are those of whichever car recorded the line. A mod's may be missing in part: one Eiger layout has no
  g across. Of 54 layouts' lines, 53 have the 18 values; the drift track's has no points.
- ✔ AC closes while loading a line whose 18-value count is 0 (its log: a payload index out of bounds); with the count
  equal to the points and a u32 0 after them (`tools/make-test-track.py`), it loads it and gives the track's length.
- ✔ On Magione: 1,754 points about 1.4 m apart, 2,455 m around, numbered from 0; the last 0.6 m from the first. `pit_lane.ai`
  has the same points' layout.
- Used for `--place <metres>`: the car on the line that far along, facing along it.

## Pictures and texts for choosing

✔ Checked on the whole install (178 cars, 2,164 skins, 21 tracks of 45 layouts). What the launcher shows
(`src/openac/launcher/library.h`):

- `cars/<car>/ui/ui_car.json`: `name`, `brand`, `class` (`street` 103, `race` 75), `specs` with `bhp` and `weight` as
  text: "160bhp", "350+bhp", "500hp", "1,495kg", "--kg" (not said).
- Its `tags`: 176 of the 178 cars have one that starts with `#`, a finer class than `class`: `#gte-gt3` (18 cars),
  `#sportscars` (37), `#small sports` (14), `#gt4` (6) ... ; many are a single car's own (`#f2004`).
- `cars/<car>/skins/<skin>/`: `preview.jpg` (the car in that skin on near-black; 1020x574 or so, 44 at 1920x1080),
  `livery.png` (its colors, 48 to 128 pixels) and `ui_skin.json` (`skinname`, often empty). Every stock skin has the two
  pictures.
- `tracks/<track>/ui[/<layout>]/`: `ui_track.json` (`name`, `country`, `length` in metres, in one file "3.602" km,
  `pitboxes`), `preview.png` (355x200) and `outline.png` (white on clear, 365x192; not always turned as the track's
  coordinates are). A layout's `name` is the track's and its own: "Brands Hatch - Indy", "Red Bull Ring GP".
- Not all of these files are JSON: some have line breaks inside strings, some a byte order mark, some are Latin-1.

## Weather

✔ Checked on the install's seven weathers (`content/weather/<name>`: `1_heavy_fog` .. `7_heavy_clouds`). Each folder
holds `weather.ini` and `colorCurves.ini` (`read_weather`, `weather_light`: `src/openac/formats/ac/weather.h`).

- `colorCurves.ini`: `[HEADER]` `HDR_OFF_MULT` (0.22 .. 0.3) and `ANGLE_GAMMA` (1.8 .. 3.4); `[HORIZON]`, `[SKY]`,
  `[SUN]`, `[AMBIENT]` each a `LOW` and a `HIGH`, `r,g,b,strength` (colour 0 .. 255; strength 0 .. 40: `3_clear`'s sun
  40 low and 20 high, its ambient 18 and 11; the cloudy weathers' sun 0). Some values end in a tab.
- `weather.ini`: `[FOG]` `COLOR` (three numbers 1.1 .. 4.5), `BLEND` (0.6 .. 1), `DISTANCE` (900 .. 12000);
  `[CLOUDS]` (see below); `[LAUNCHER]` `NAME`.
- A colour, in display space (see "Materials", "Light"), is rgb / 255 x strength x `HDR_OFF_MULT`. ✔ Drawn so, the
  sun and the ambient light give AC's colours on the Nordschleife's grid (the sun 31 degrees up, `3_clear`): fitted to
  AC's picture, the sun is 5.0, 4.1, 3.2 and the ambient 1.26, against 4.5, 4.0, 3.4 and 1.46 read so. ❓ A colour goes
  from `LOW` to `HIGH` a share 1 - (1 - sin elevation)^`ANGLE_GAMMA` of the way (LOW a sun on the horizon, HIGH one
  overhead). The fog's colour is `COLOR` x `HDR_OFF_MULT`. ✔ Its share is `BLEND` tanh(4 z / `DISTANCE`), z the depth
  along the view, mixed in display space (0.320, 0.718 and 0.912 measured, 0.319, 0.718 and 0.912 computed; `DISTANCE`
  8000 and 2000). In the headset z is the distance from the eye instead, or the haze would swim as the head turns.
- The sky is drawn from them (`src/openac/render/shaders/sky.glsl`), in display space. ✔ Measured against AC's
  pictures (post-processing off, Magione's grid, sky pixels told apart by their direction), with test weathers that
  each give one colour a channel of its own:
  - 1.5 x the horizon's colour going to `[SKY]`'s overhead by the square root of the height's sine (0.525 of the way
    16 degrees up); the horizon's alone at and below it.
  - Plus `[SUN]`'s colour x (0.176 cos^40 a + 0.105 cos^4 a), a the angle from the sun: white within about 20 degrees
    of a low sun, gone 90 degrees away. The sun lights none of the fog's share.
  - All of that goes to 0.76 x `[AMBIENT]`'s colour by the fog's share of the sky, min(1, 900 / `DISTANCE`): all of it
    at 900 m (the heavy fog's white sky), half at 1800 m, a ninth at 8000 m (the clear sky's). `BLEND` and the fog's
    colour have no part in the sky (a green fog left it as it was).
  - Drawn so, `3_clear` (10:00, 13:00 and 17:00), `2_light_fog` and `1_heavy_fog` come within 1 to 4 levels of AC's
    sky away from its fences.
  - Then the clouds over it, before the fog (below), the sky at most white under them. ✔ Over a dim sky (no colour
    past white) `5_light_clouds`' clouds drawn black let through the same share of it in AC as here: about 0.14, 0.11
    and 0.07 at 32, 48 and 64 degrees up. Over its own sky, past white overhead, AC's black clouds leave about 0.13 of
    white, and its own clouds no blue at all; laid over the sky before it is cut to white, they let twice that through
    and the sky shows blue between them.
  - Not yet: the sun's disc is ours (about 0.7 degrees across, 4 x its colour; as much of it as the clouds leave).
- `[CLOUDS]` (`cloud_places`, `src/openac/render/shaders/sky.glsl` `cloud_color`): `NUMBER` (0 .. 50; 0 in the clear
  and foggy weathers), `WIDTH` and `HEIGHT` (6 .. 25 and 2.5 .. 12), `RADIUS` (6 or 10), `COVER` (0 .. 1), `CUTOFF`
  (0.5 .. 0.85), `COLOR` (0.2 .. 3.05; the files' comments say 0 .. 1), `BASE_SPEED_MULT`. The pictures are the game's
  `content/texture/clouds/cloud1C.dds` .. `cloud7C.dds` (RGBA: the alpha a photograph of the cloud, the colour a
  darker copy of it on white); its `256`, `512` and `1024` folders hold `cloud1b` .. `cloud10b` (luminance and alpha,
  not seen in the sky). Measured with test weathers against AC's pictures, as the sky was:
  - Each cloud is one of the pictures on a `WIDTH` x `HEIGHT` quad `RADIUS` away, facing the eyes. ✔ Facing them,
    not standing upright: 500 1 x 1 clouds at `RADIUS` 10 came out about 1.1 to 1.3 degrees tall at every height up
    to 72 degrees, as facing quads do here; upright ones shrink to half of that at 60 degrees. ✔ Its size goes
    as 1 / `RADIUS`: 2 x 1 quads came out 11 degrees wide at `RADIUS` 10 and 22 at 5. The picture is seen the way it
    is stored, not mirrored. AC lays them out at random each time it starts.
  - ❓ Their middles are 12 degrees or more above the horizon (small clouds at `RADIUS` 10 had theirs between 12 and
    16), and fitted on the four cloudy weathers' skies, evenly over the sphere above that. open-ac's layout: one
    cloud in each equal slice of the way around (anywhere in it), its height at random, its picture at random, drawn
    in a random order; a new one each time a drive is read (`--cloud-seed` repeats one).
  - Over each other, each by its alpha. ✔ `COVER` scales how much of the sky the whole layer hides: at 0.5, never
    more than half of it however many clouds overlap.
  - Their colour, display space: ✔ `CUTOFF` / 2 x `COLOR` x the pictures' shade, plus (1 - `CUTOFF`) / 2 x (`[SUN]`'s
    colour + `[AMBIENT]`'s), as the sky's colours are read (`HDR_OFF_MULT` included). The sun and the ambient light
    count the same and do not change with the direction to the sun (one in red and the other in green came out
    equal across the sky). ❓ `COLOR` counts at most 1 (`5_light_clouds`' 3.05 drawn as it is comes out far brighter
    than AC's grey), the colour is at most white, and the shade is the pictures' alpha (their colour as the shade
    gives `5_light_clouds` dark streaks AC does not have).
  - Drawn so (open-ac's own layout), the four cloudy weathers' skies at Magione's grid, 8 to 30 degrees up, have
    medians within 6 (`4_mid_clear`), 20 (`5_light_clouds`), 11 (`6_mid_clouds`, flatter: AC's has more light and
    dark in it) and 29 levels (`7_heavy_clouds`, darker) of AC's; AC's clouds are crisper. From 32 to 56 degrees
    (a 120-degree view) `5_light_clouds` is within 10 levels of AC's grey.
  - Not yet: the clouds' drift (`BASE_SPEED_MULT`, and `cfg/race.ini` `[LIGHTING]` `CLOUD_SPEED`).
- The sun lights the scene with `[SUN]`'s colour, the ambient is `[AMBIENT]`'s.
- `system/cfg/colorCurves.ini` and `system/cfg/weather.ini` hold a weather of the same keys (not used here);
  `system/cfg/graphics.ini` `[DX11]` `SKYBOX_REFLECTION_GAIN` is 1.5 (❓ a gain on reflections of the sky, not used).

## Track surfaces

✔ Checked on magione and the game's `system/data/surfaces.ini`.
- `surfaces.ini`: `[SURFACE_n]` sections with `KEY` (a name), `FRICTION` (the grip factor, 1 for plain road),
  `DAMPING` (a drag on a car rolling on it: 0 on tarmac, 0.1 on the game's sand), `IS_VALID_TRACK` (0 where a lap
  is invalidated), `IS_PITLANE`, and sound and vibration keys. The game's own file defines ROAD, GRASS, KERB and
  SAND; a track's `data/surfaces.ini` adds its own (magione: PITLANE, TARMACA..E, OUT, CURB, CONCRETE, CUT and two
  grass kinds; KERB again with the same values).
- A mesh is physical when its name is digits and then a surface's key: `10TARMACA5666`, `01SAND003`, `09KERB001`
  (on magione, 270 such meshes, 368 thousand triangles). The digits come first, the key follows, anything after it
  is free. Names that are digits and `WALL` (`07WALL002`) match no key: they are the walls and barriers.
- ✔ A key further on in the name counts too: Brands Hatch's pit boxes stand on `15CNC_PITS` and `16CNC_PITS` (its
  keys PITS and CNCPTS; nothing else physical under them), where the game's car rests on the floor (measured
  2026-12-14, see "Tracks"). open-ac takes the longest key the name goes on with, else the longest it holds further
  on. In the install's 25 tracks four names go by the second rule: those two, Laguna Seca's `06RDGRAVEL008`
  (GRAVEL; the only ground under it) and Shutoko Revival Project's `1LAPCUT` (CUT, a collision mesh). The game's log
  names a mesh that holds two keys (`ERROR: Mesh 02KERBHIGH03 CAN BE: KERB KERBHIGH`, quoted on assettocorsamods.net);
  which it then takes is unknown.
- The road's physical meshes are not drawn (their renderable flag is 0); the grass, sand and curbs are drawn and
  physical at once. Walls are not drawn.
- ❓ The sound and feel keys (community documentation only, unchecked): `SIN_HEIGHT` a bump's height in meters and
  `SIN_LENGTH` its spacing (sources disagree whether as a length or as waves a meter); `FF_EFFECT`, `VIBRATION_GAIN`
  and `VIBRATION_LENGTH` undocumented. `VIBRATION_GAIN` 0.1 to 1 and `VIBRATION_LENGTH` 0.05 to 3 where set, on kerbs,
  drains, grilles, rough concrete and grass (the game's KERB 1 and 1.5; Monza's GRILL 0.1 and 0.05; the
  Nordschleife's CNC-KRS 0.8 and 3); open-ac reads them as a size and a spacing in meters (docs/FEEL.md, the road).

## Force feedback

❓ Community documentation only; no reference from the game's makers. The meanings below are to be checked against
recordings of the force the game sends (docs/FEEL.md).
- The player's `cfg/controls.ini`: `[STEER]` `LOCK` the wheel's turn in degrees, `FF_GAIN` the overall gain,
  `FILTER_FF` a smoothing of the force (guides set 0: it adds delay); `[FF_TWEAKS]` `MIN_FF` a least force (for
  wheels that do not move under a small one), `CENTER_BOOST_GAIN` a gain on the force within `CENTER_BOOST_RANGE` of
  the center; `[FF_ENHANCEMENT]` `CURBS`, `ROAD`, `SLIPS`, `ABS` the added effects' strengths; `[FF_ENHANCEMENT_2]`
  `UNDERSTEER` a lightening in understeer; `[FF_SKIP_STEPS]` `VALUE` 1 halves how often the force is sent.
- `cfg/ff_post_process.ini`: `[HEADER]` `ENABLED`, `TYPE` `GAMMA` (the force to the power `[GAMMA]` `VALUE`) or `LUT`
  (`[LUT]` `CURVE`, a curve file in `cfg`: a wheel's measured linearization).
- `cfg/user_ff.ini`: a section for each car with `VALUE`, a gain on that car's force (1 as it is).
- `car.ini` `[CONTROLS]`: `FFMULT` scales the car's steering force into the force sent (as a maker of the game
  explained it, quoted on a forum); `STEER_ASSIST` an exponent on the force.
- Seen from outside the game (a published log of its force-feedback calls under Wine, a G29 offering a constant force
  only): it sets the wheel's own centering to 0, makes one constant force of unlimited length, plays it, and then
  changes its level in place about every 3 ms (333 times a second), at times to the full scale. Whether it uses
  springs or dampers on a wheel that offers them is not known.
- The telemetry's physics page (the layout community readers document) has `finalFF`, the force sent (about -1..1).
  The kerb, slip, road and ABS vibration fields some readers list are from the game's later titles, not this one.

## Physics keys

The keys the simulation reads (sim/car_spec.h), in the files' own terms (their comments, checked on stock cars);
docs/PHYSICS.md says what the simulation does with each.
- `car.ini` [BASIC]: `TOTALMASS` kg with the driver; `INERTIA` the width, height and length of a box the body's
  inertia is taken from; `GRAPHICS_OFFSET` moves the 3D model only, from the center of gravity (y about minus the
  center of gravity's height, so the model's origin is at the ground). [CONTROLS]: `STEER_LOCK` degrees of the
  steering wheel from center to full lock, `STEER_RATIO` steering wheel degrees per road wheel degree.
  ✔ The ratio is negative in 32 of the install's 178 cars (most of the Lotuses, Toyotas and Nissans, the Alfa Romeo GTA's
  -16): the game turns the wheels by its size. The GTA at a crawl at full lock (450 degrees at its wheel, under 2 degrees of
  slip) turns at a rate that puts its front wheels at 29 degrees (450 / 16 = 28); taken as written they would turn 450.
- `suspensions.ini` [BASIC]: `WHEELBASE` m; `CG_LOCATION` the front's share of the weight (0..1). [FRONT] / [REAR]:
  `TRACK` m; `BASEY` the wheel center's height below the center of gravity (negative), so the center of gravity
  sits at the wheel's radius plus |BASEY| over the ground (less the tire's give: checked against GRAPHICS_OFFSET
  on stock road cars, docs/PHYSICS.md); `ROD_LENGTH` positive raises the ride height, per its comment ❓;
  `SPRING_RATE` and `PROGRESSIVE_SPRING_RATE` the wheel rate (N/m, N/m per m); `BUMP_STOP_RATE`;
  `BUMPSTOP_UP` / `BUMPSTOP_DN` m from the suspension's design position to the upper and lower stops;
  `PACKER_RANGE` the travel before the packers ❓ (its reference is not clear: unused); `DAMP_BUMP`, `DAMP_REBOUND`
  and their `DAMP_FAST_*` with `*THRESHOLD` speeds (wheel rates, N s/m). [ARB] `FRONT`, `REAR` stiffnesses.
  `TYPE` `DWB` (double wishbones), `STRUT`, `AXLE` and others. The hardpoints ❓ (read so; their files' comments do
  not say): x, y, z in meters from the wheel's center, x inboard, y up, z forward (a wishbone's front chassis point
  has the larger z). `WBCAR_*` the chassis's ends of the wishbones and `WBTYRE_*` the hub's, `WBCAR_STEER` and
  `WBTYRE_STEER` the track rod's; `STRUT_CAR` the strut's top and `STRUT_TYRE` its foot (on the strut cars
  checked, the same point as `WBTYRE_BOTTOM`). The steering axis read so, through `WBTYRE_BOTTOM` and `WBTYRE_TOP`
  (DWB) or `STRUT_CAR` (STRUT), met the ground (a wheel's radius below the center) at a caster, kingpin
  inclination, trail ahead of the contact patch and scrub radius of: the Abarth 500 3.3 degrees, 10.4, 28 mm,
  10 mm; the BMW M3 E30 9.0, 7.5, 54, 32; the Mazda MX-5 ND 8.0, 14.5, 26, 49 (as such cars are built).
- `tyres.ini`: [COMPOUND_DEFAULT] `INDEX` picks the compound: 0 the [FRONT] / [REAR] sections, n the [FRONT_n] /
  [REAR_n] ones ❓ (index 1 as [FRONT_1] is our reading). Per compound: `RADIUS`, `WIDTH` m; `ANGULAR_INERTIA`
  kg m²; `RATE` the tire's vertical stiffness N/m; `DX_REF`, `DY_REF` grip at the reference load `FZ0` N;
  `LS_EXPX`, `LS_EXPY` load sensitivity exponents; `FRICTION_LIMIT_ANGLE` the slip angle of peak grip, degrees;
  `FALLOFF_LEVEL` the grip left well past the peak, `FALLOFF_SPEED` how soon; `CAMBER_GAIN`; `DCAMBER_0`,
  `DCAMBER_1`: grip times 1 - (c DCAMBER_0 + c² DCAMBER_1), c the camber's size in radians;
  `ROLLING_RESISTANCE_0` (constant), `_1` (times speed squared), `_SLIP` (times slip angle).
- `engine.ini` [HEADER] `POWER_CURVE`: a table of torque (N m) by rpm ❓ (at the engine or the wheels is not
  stated: taken as the engine's). [ENGINE_DATA] `INERTIA`, `MINIMUM` idle rpm, `LIMITER` rpm. [COAST_REF] `RPM` and
  `TORQUE`: the engine's braking torque at that rpm with the throttle closed. [TURBO_n] `MAX_BOOST`, `WASTEGATE`,
  `REFERENCE_RPM`, `GAMMA`, `LAG_UP`, `LAG_DN`; boost multiplies torque by (1 + boost).
- `drivetrain.ini` [TRACTION] `TYPE` RWD, FWD or AWD; [GEARS] `COUNT`, `GEAR_n`, `GEAR_R`, `FINAL`;
  [DIFFERENTIAL] `POWER`, `COAST` (lock fractions), `PRELOAD`; [CLUTCH] `MAX_TORQUE`; [AUTOCLUTCH] `MIN_RPM`,
  `MAX_RPM`; [AUTO_SHIFTER] `UP`, `DOWN` rpm.
- `brakes.ini` [DATA]: `MAX_TORQUE` N m, `FRONT_SHARE`, `HANDBRAKE_TORQUE`.
- `aero.ini` [WING_n]: `CHORD`, `SPAN` m (the area is their product); `POSITION` from the center of gravity;
  `LUT_AOA_CL` / `LUT_AOA_CD` tables by angle of attack (degrees), times `CL_GAIN` / `CD_GAIN`; `ANGLE`. ✔ A
  positive coefficient is downforce, a negative one lift: the Abarth 500's wings add up to -0.25 m² (coefficient × area), and
  in the game the load on its wheels falls with speed as -0.29 and -0.31 m² do (two drives up to 107 km/h). The stock race
  cars' are positive (the F2004's 3.3 m²). The BODY "wing" carries the drag.
