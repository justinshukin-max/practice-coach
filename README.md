# Practice Coach (Geode mod for Geometry Dash 2.2091)

Paste a level ID: the coach downloads the level, builds a new drill level and a runs level from its hard
parts, learns how you play and keeps redesigning your practice as you improve.

Built for **Geometry Dash 2.2091** with **Geode 6.1.0**, the current versions as of December 2026.

## How you use it

1. Copy a level ID. In GD go to **Create → My Levels → Coach** (or press **Coach** on any online level's page).
2. Press **Create practice set**. The mod downloads the level and makes two levels in My Levels:
   - **Drills <name>**: a brand-new level built from drill stations, one after another:
     *your death spot* (once you've played) → *small pieces* → *pieces chained together* → *full section*.
     Sections where triggers move the blocks can't be cut out, so they're practiced in Runs instead.
   - **Runs <name>**: the real level with a start position at every hard part, plus *hardest part to the
     end* and a *full run from 0%*.
3. Press **Play** and pick how to practice. Nerfed and Buffed **change the level itself**, following how
   GD creators nerf and buff levels (e.g. Silent clubstep and Sakupen Hell's nerfs, Buffbath / Deambath's
   buffs: wider or tighter ship and wave gaps, fewer or extra spikes):
   - **Nerfed:** removes every hazard that has killed you, hazards along the path your runs take, half the
     spikes in crowded spots of the hard parts, and blocks hanging over your path (and wave floors), giving
     the "wider gaps" nerf. It only ever *removes* things, and never a floor you stand on, an orb, a pad or a
     portal. Game speed 80%, smaller pieces.
   - **Buffed:** adds spikes tight around the band your successful runs went through, across the whole
     level: the "tighter gaps" buff. They're never inside that band, so your proven path stays possible.
     Game speed 110%, full sections only, more clean runs.
   - A note at the start of the level says exactly what changed.
4. The coach bar at the top shows the drill, your clean runs, your deaths and the game speed.
   **◀ ▶** switch drills, **Loop** restarts the drill when you reach its end, and **Slow-mo** cycles
   100 / 85 / 70 / 55%. Clean runs only count at full speed. After 8 deaths in a row on one drill the
   coach slows things down for you, and speeds back up as you get it clean.

## Start positions

The coach only starts you **where one of your runs really was and then kept going**, never at a guess.
- Drill stations are built only from those known places.
- Parts with **moving blocks** (a start position skips the triggers that move them into place, which is
  why you could spawn outside the level) and parts you haven't got through yet use **checkpoint practice**
  in the Runs level instead. The coach turns on practice mode, you play up to the part, and the moment you
  get there it places a GD practice checkpoint (with every trigger in its real state) and loops it.

## How the coach learns you

- **Where you die and how far you get**: every attempt on the real level (normal or practice mode) and
  in the Runs level is recorded, including your best run from 0%.
- **How you move**: where your icon is (mode, speed, gravity, height) all through the level. Start
  positions use it, so small pieces in the middle of a section start you exactly where you really are.
- **How you click**: it compares the attempts that died at a spot with the ones that got through, and
  tells you things like *"62%: when you die you click ~40 ms later than in runs that make it"* or
  *"you often don't click here when you die"*. These tips show up on the drills and in the report.
- **Redesign**: when you leave a practice level (or after 5+ attempts on the real level), the practice
  set is rebuilt. Mastered sections drop out (they come back as a short review only if they're still the
  hardest), spots where you die more get extra drills and more clean runs, and newly unlocked small pieces
  appear.
- **Coach report** (pause menu or the Coach popup): attempts, best from 0%, a where-you-die chart, practice
  totals and timing tips.

## Building / installing

### Easiest: let GitHub build it (no programs to install)
1. Make a free GitHub account and a new repository. Upload everything in this folder, including the
   hidden `.github` folder.
2. Open the **Actions** tab. The *Build Geode Mod* workflow builds Windows, macOS, iOS and Android
   automatically (about 10 minutes).
3. Download **Build Output** from the finished run and unzip it to get `local.practice-coach.geode`.
4. Put that file in your GD `geode/mods` folder. On Steam: right-click GD → Manage → Browse local files
   → `geode` → `mods`. Restart GD.

### Locally
Install the Geode CLI and SDK ([docs.geode-sdk.org](https://docs.geode-sdk.org) → Getting Started),
then run `geode build` in this folder.

The **Node IDs** mod is optional. With it, the Coach button sits neatly next to *New* in My Levels.

## Settings (Geode → Practice Coach → settings)
| Setting | Default | |
|---|---|---|
| Ask Original / Nerfed / Buffed | on | ask when you press Play on a practice level |
| Clean runs per drill | 3 | clean runs in a row before a drill counts as done |
| Small pieces | on | cut sections into pieces and chains |
| Slow-mo help / after deaths | on / 8 | slow down when you're stuck on a drill |
| Auto-redesign | on | rebuild the practice set from your progress |
| Auto-advance | on | go to the next section when one is done |
| Loop sections | on | restart a section when you reach its end |
| Start at section 1 | on | jump to section 1 when the practice level opens |
| Run-up time | 1.0 s | how early before the hard part the start position goes |
| Section labels | on | the SECTION / END text in the level |
| Learn from my attempts | on | record deaths and positions while you play |

## Good to know
- **Platformer levels aren't supported.** The coach needs a level that goes left to right.
- **Start positions are exact once you've played the real level** past that point. Before that they're
  estimates, and small pieces in the middle of a section stay locked until you have. The set redesigns
  itself after you play, or press Create again.
- **Split paths and fake portals:** when two different portals sit at the same spot, the coach can't know
  which one you take. Your recording fixes this as well.
- **Triggers before a start position:** like any start position, GD decides what moved or changed color
  before that point. That's the game's behavior, the same as with start positions you place yourself.
- **The coach runs in Play, not in the editor's playtest.** It also works on your own copies of the
  same level, as long as you made a practice set for it at least once.
- **Drill stations show the level's blocks and decorations but not its triggers**, so colors and effects
  look plainer there. The gameplay is identical, which is why sections with moving blocks only go in Runs.
- **Slow-mo** slows the game, not the music.
- **Don't upload the practice levels.** They're someone else's level.

## For tinkerers
- `src/core/` holds the coach logic (parsing, analysis, profile and timing tips, practice planning, level
  building). It has no GD dependencies, and `test/run_tests.sh` tests it on any PC.
- `src/GameBridge.cpp` connects to GD: object types, level data, saved data, building the practice set.
- `src/CoachPopup.cpp` (paste ID), `src/DifficultyPopup.cpp` (Original / Nerfed / Buffed),
  `src/ReportPopup.cpp` (report), and `src/main.cpp` (buttons, in-game coach, recording).

The Geode team doesn't accept mods written mostly by AI on its official mod index, so this one is for your
own use. You can build it, use it and share it with friends.
