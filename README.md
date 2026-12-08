# Practice Coach (Geode mod for Geometry Dash 2.2091)

Paste a level ID and the coach downloads that level from the GD servers, finds its hardest parts and
builds a practice copy in **My Levels**. When you play the copy, an on-screen coach drops you at a hard
section, loops it, and counts your clean runs.

Built for **Geometry Dash 2.2091** with **Geode 6.1.0**, the current versions as of December 2026.

## How you use it

1. Copy a level ID (for example from a YouTube description or the level's page).
2. In GD go to **Create → My Levels** (the screen with the *New* button) and press **Coach**.
   There's also a **Coach** button on any online level's page.
3. The ID is pasted for you if it's on your clipboard. Otherwise press **Paste**. Choose how many sections
   (1–10) and how long each one is (2–10 s), then press **Create practice level**.
4. The mod downloads the level (the same way the game does when you open a level), studies it and
   creates **"Practice &lt;name&gt;"** in My Levels. Press **Open it**.
5. Press **Play** on that level (not the editor's playtest). At the top of the screen:
   - **◀ ▶** switch between sections
   - **Loop: ON/OFF** — when you reach the end of a section you're sent back to its start
   - `clean 2/3` counts runs in a row without dying. At the goal (3 by default) the coach congratulates
     you and moves to the next section.

You can open the practice level in the editor like any level. Each section has a start position, a
"SECTION n – HARDEST #k" label with the reasons it's hard, and an "END n" label.

## What the "bot" actually does

It's a rule-based coach, not an online AI, so it works offline, costs nothing and gives the same result
every time.

- **Reads the whole level.** It works out the timing from the speed portals, and tracks game mode, mini,
  gravity, mirror and dual from the portals. It asks GD itself whether each object is a block, a spike, an
  orb, a pad and so on.
- **Scores every half second** by how much happens: orbs and clicks, pads, portal changes, spikes and
  blocks. Harder modes weigh more (wave > swing > ship and spider > UFO > ball and robot > cube), and so do
  mini, dual and mirror.
- **Picks the hardest non-overlapping stretches.** Each start position goes about 1 s before the hard
  part (setting *Run-up time*). If a portal is in that gap, it goes right after the portal, so you start in
  the correct mode.
- **Learns from you.** While you play any online level (normal or practice mode), the mod remembers where
  you die and where your icon was. Next time you make a practice level for that level:
  - the parts where *you* die most are ranked highest
  - start positions use your real height, mode, speed and gravity at that point, not an estimate
- **Copies everything else untouched.** Every original object stays in place, so the gameplay is exactly
  the real level's. Only start positions and labels are added; start positions the creator left in the
  level are removed.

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
| Clean runs per section | 3 | clean runs in a row before a section counts as done |
| Auto-advance | on | go to the next section when one is done |
| Loop sections | on | restart a section when you reach its end |
| Start at section 1 | on | jump to section 1 when the practice level opens |
| Run-up time | 1.0 s | how early before the hard part the start position goes |
| Section labels | on | the SECTION / END text in the level |
| Learn from my attempts | on | record deaths and positions while you play |

## Good to know
- **Platformer levels aren't supported.** The coach needs a level that goes left to right.
- **Start positions are exact once you've played the real level** past that point. Before that they're
  estimates; the popup says which kind you got. If one is off, play the original level once and make the
  practice level again.
- **Split paths and fake portals:** when two different portals sit at the same spot, the coach can't know
  which one you take. Your recording fixes this as well.
- **Triggers before a start position:** like any start position, GD decides what moved or changed color
  before that point. That's the game's behavior, the same as with start positions you place yourself.
- **The coach runs in Play, not in the editor's playtest.** It also works on your own copies of the
  same level, as long as you made a practice level for it at least once.
- **Don't upload the practice copy.** It's someone else's level.

## For tinkerers
- `src/core/` holds the coach logic. It has no GD dependencies, and `test/run_tests.sh` tests it on any PC.
- `src/GameBridge.cpp` connects to GD: object types, unpacking and packing level data, and saved data.
- `src/CoachPopup.cpp` is the paste-ID popup and download. `src/main.cpp` has the buttons and the in-game
  coach.

The Geode team doesn't accept mods written mostly by AI on its official mod index, so this one is for your
own use. You can build it, use it and share it with friends.
