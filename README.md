# Slipblocks (working title)

A sliding-block color puzzle: drag each block through free space to a door of its color. Gray doors
show a number that drops by one for every block that leaves; at zero they open and show their color.
C++20, SDL3, CMake. Shapes, letters and sounds are all made in code; there are no asset files.

<p align="center">
  <img src="docs/start.png" width="30%" alt="Level 40: a stepped board with two gray doors that still count down">
  <img src="docs/drag.png" width="30%" alt="Level 100: a pink block has just left and an orange one is being dragged">
  <img src="docs/win.png" width="30%" alt="Level 25 cleared with three stars">
</p>

## Build and run

    brew install sdl3 cmake ninja        # once
    cmake -S . -B build -G Ninja && cmake --build build
    ./build/slipblocks                   # --level N [--moves] opens any level, locked or not
    ./build/tests                        # rules, and every level solved by dragging

iOS (needs Xcode; SDL3 is downloaded and built in):

    export DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer
    cmake -S . -B build-ios -G Xcode -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_DEPLOYMENT_TARGET=15.0
    open build-ios/slipblocks.xcodeproj  # pick a team under Signing to run on a phone

`-DBUNDLE_ID=...` sets the app identifier. The icon is drawn by the game itself:
`./build/slipblocks --icon ios/Assets.xcassets/AppIcon.appiconset/icon.png`.

Mac release, a signed and notarized disk image that runs on Apple Silicon and Intel without Homebrew:

    macos/release.sh             # build-mac/Slipblocks-<version>.dmg; the version is in CMakeLists.txt
    NOTARIZE=0 macos/release.sh  # only build and sign

## Modes

- **Timed**: the clock starts at the first touch. Stars for time left: half, a quarter.
- **Moves**: a move is one drag that changes a block's place or takes it out. Three stars for
  matching the best solution known.

## Layout

| Folder | What |
|---|---|
| `core/` | Rules, dragging, solver. No SDL. |
| `game/` | The app. `draw.*`: gradients, glows, additive light, text; `app.cpp`: everything on screen |
| `tools/levelgen.cpp` | Makes the level pack |
| `levels/levels.txt` | The pack, as text that can be edited by hand; built into the app |

## Levels

    ./build/levelgen 500 levels/levels.txt 1     # count, file, seed: same arguments, same pack

A first board is built backwards: each block comes in through its own door, and now and then one is
shifted to make room. In reverse that is a solution. The board is then changed step by step (colors
swapped, blocks and doors moved) and solved again each time, towards the difficulty wanted. The full
pack takes about half a minute.

`planFor` in `tools/levelgen.cpp` sets the board size, colors, fill, locks and target difficulty
for each place in the game, from the level's number alone, so a longer pack keeps its first levels.
Each color has one door, exactly as wide as its widest block. Every 10th level is a hard one and the next a rest.

Letting a block out never hurts, so every solution needs one move per block plus some *detours*
(moves that only make room). The solver searches the number of detours; `proven 1` in the pack means
no shorter solution exists.

More blocks alone only make more swipes. What makes a person think is measured by `Feel` in
`core/solver.hpp`: few blocks that can leave at once (`ready`), colors mixed (`cluster`), many
detours in a row before anything leaves (`stuck`), and many shifts needed by a player who shifts at
random (`wander`). Difficulty = 4.5 x log2(1 + wander) + 3 x detours + 3 x stuck. The tests print
these per level range and fail when levels get obvious or stop getting harder.

## Not done yet

Android project, music. Time limits come from a formula and need playtesting.

## License

MIT, see `LICENSE`. SDL3, built into the releases, has its own zlib license.
