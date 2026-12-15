# Design language: Showroom

How open-ac's screens look: the manager on the PC, the menus and the HUD. The values are in `design/tokens.json`
(the Design Tokens Community Group format), which every UI reads from; this page says how to use them. Nothing here
depends on a UI library.

## The idea

A showroom floor: each car and track presented on its own plinth under soft light, with plenty of space around it.
Wide, confident headlines; one strong color; and sizes that swing hard between huge and small. That contrast is where
the drama comes from, not color or decoration.

Two themes share every size, shape and font, differing only in color:

- **Light**: ink on a pale floor, white plinths with a soft low shadow.
- **Night**: the same floor after closing, lit only over the cars. Plinths are a lighter surface with a hairline edge
  (shadows don't read on dark), and a soft pool of light under each car replaces the floor line.

## Color

Each role (`color.light.*`, `color.night.*`) has one use:

| Role | Use |
| --- | --- |
| `ground` | The background |
| `surface` | Cards and panels |
| `track` | A meter's empty part, the launcher's session bar |
| `hairline` | Rules, and card edges at night |
| `text`, `text-2`, `text-body` | Text; secondary text; long copy |
| `index` | The thin index numbers behind names (decoration only) |
| `accent` | Racing blue: the one action that matters on a screen, "on the headset", progress, a selected card's edge |
| `on-accent` | Text on an accent fill |
| `caution` | Something that needs the player: content that exists only on the headset |
| `danger` | What stops an action until the player acts: too little room to pack a track (the action greyed out beside it) |

- One accent. A screen has at most one accent-filled button.
- Status never relies on color alone: a chip or dot always carries its words, and its shape differs (a filled dot,
  a ring, a triangle).
- Text meets 4.5:1 against what it sits on (3:1 at 24 px and up). `text-2` meets 4.5:1 on both `ground` and `surface`.

## Type

- **Archivo** for headlines, figures and names, at width 125 (expanded); names at width 110. **Inter** for everything
  else. Both are under the SIL Open Font License.
- **Hero figures**: one per screen, the number that matters ("41.2" GB free), huge and thin (`typography.hero`). Beside
  it, a small heavy word in caps ("GB FREE", `typography.beside`) and a plain line under that.
- Headlines are heavy and tight; labels over sections are small tracked caps (`typography.label`).
- At night thin strokes thin out further: hero figures go from weight 200 to 250, body text from 400 to 420.

## Shapes and space

- Cards and panels: 20 px corners (`radius.card`). Buttons, chips and meters are fully round.
- Anything pressed is at least 44 px tall.
- Spacing comes from `dimension.space` (4 px steps up to 24, then 32, 40, 56, 64). Sections breathe: 40 to 64 px between
  them.
- Lists of cars and tracks are cards in a grid; each card shows a thin index number behind the name, the status at its
  top right, the car's picture (a line drawing when there is none), the name, and one action.

## Controls

- **Primary**: accent fill, pill-shaped, `on-accent` text. One per screen.
- **Secondary**: a 1.5 px outline in `text`, pill-shaped.
- **Tertiary**: underlined text.
- **Meters**: a round-ended bar, 10 px tall (6 px inside a card), in `track`, filled in `text` shades with the accent
  for what is about to change.
- **A choice of one**: the choices as words in a row (Archivo, width 104), the chosen one in `text` at weight 800, the
  others in `text-2` at 300. No pill, box or switch around them; on and off are the words Off and On. Each word keeps
  its heavy width, so nothing moves when the choice does (`assets/ui/words.rcss`).
- **An amount**: a gauge of ticks with a needle, and its figure beside it. In the launcher's rows a hairline ruler:
  21 ticks (every fifth taller) lit up to the needle with the line, the needle in the accent; the time of day the same
  as a strip of 24 hours, solid by day and dotted at night.

## The HUD

- Modules sit on the scene with no panel behind them. Text has a halo (`hud.halo-glow`, 3 px, and `hud.halo-outline`,
  1 px); a meter runs in a groove (`hud.groove`, with a 1.5 px `hud.groove-rim`). The one solid shape is the chalk
  block behind the gear, in `text`.
- Figures are Archivo at width 125 (light for the big ones, extra bold for the small words beside them); labels are
  tracked caps.
- Gained time is the accent; lost time is `caution`. Each also has its sign.
- `assets/hud/theme/openac-theme.rcss` carries these as RCSS custom properties and classes, generated from this file
  by `tools/hud-theme.py` (docs/HUD.md).
