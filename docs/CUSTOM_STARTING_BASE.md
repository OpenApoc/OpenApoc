# Custom Starting Base

Custom Starting Base adds an optional planner when starting a campaign. The player chooses Slums, Warehouses or Random, then places the starting facilities manually or with Auto Layout. Every start uses the facility counts for its difficulty. Completed facilities are free and ready on day one. Starting funds, personnel, vehicles, equipment, construction costs and the save format use the existing campaign rules. [OpenApoc Issue #1207](https://github.com/OpenApoc/OpenApoc/issues/1207)

## Campaign startup

1. Select the option and difficulty in `DifficultyMenu`. With the option off, proceed directly to the standard random start.
2. Load the difficulty and mods, seed the city and initialize the campaign. Find buildings with a base grid that have no initial alien infestation. A bounded search tests whether the starting rooms fit each distinct grid.
3. If planning is enabled, select a location category. Choose one eligible building at random from that category. Edit its detached layout while the city is idle. Reset clears the plan and keeps the access lift. Back and Escape return to the preceding screen.
4. Once every room is placed, confirm the plan. Build the facilities with the normal `Base` API so it creates the real labs and other facility state. Grant the standard player and organization property, then open the city.

The preview calls `Base::canBuildFacility` with the free-placement flag. It never grants funds, staff or equipment. The solver tries large rooms first and skips permutations of rooms that occupy the same number of tiles. The standard path draws from candidate positions in the original order, with a bounded fallback when a mod makes random placement impractical. A stable commit order also keeps lab creation independent of the order in which the player clicked the rooms.

## Files

| File | Purpose |
| --- | --- |
| `framework/options.cpp`, `framework/options.h` | Register and declare the persisted option. |
| `game/state/CMakeLists.txt` | Add the planner to the game-state library. |
| `game/state/city/base.cpp`, `game/state/city/base.h` | Share grid initialization and facility placement checks with the preview. |
| `game/state/city/startingbaselayout.cpp`, `game/state/city/startingbaselayout.h` | Represent an uncommitted layout, search for a complete fit and build the confirmed rooms. |
| `game/state/gamestate.cpp`, `game/state/gamestate.h` | Find eligible buildings and grant the existing starting property after placement. |
| `game/ui/CMakeLists.txt` | Add the campaign loading and planner screens to the UI library. |
| `game/ui/components/basegraphics.cpp` | Render an isolated floor tile with the existing floor sprite. |
| `game/ui/general/difficultymenu.cpp`, `game/ui/general/difficultymenu.h` | Show the option and start the loading stage for the chosen difficulty. |
| `game/ui/general/moreoptions.cpp` | Expose the same option in More Options. |
| `game/ui/general/startingbasescreen.cpp`, `game/ui/general/startingbasescreen.h` | Provide location selection, editing and confirmation with the existing UI controls. |
| `data/languages/openapoc.pot`, `data/languages/openapoc_ru_RU.po` | Register the new messages and their Russian translations in the normal Gettext catalog. |
| `tests/CMakeLists.txt`, `tests/test_starting_base.cpp` | Register the regression test and cover all five difficulties and three location choices. |
| `docs/CUSTOM_STARTING_BASE.md` | Explain the change and how to verify it. |

## Build and test

Follow the platform dependency setup in [DEVELOPMENT.md](../DEVELOPMENT.md). Use a lawful X-COM Apocalypse CD image or extracted CD tree. `EXTRACT_DATA=ON` generates the required campaign and map data into the working tree for the test targets.

```sh
git submodule update --init --recursive
cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo -DBUILD_LAUNCHER=ON \
  -DENABLE_TESTS=ON -DEXTRACT_DATA=ON -DCD_PATH=/path/to/cd.iso
cmake --build build
ctest --test-dir build --output-on-failure
```

Use `ctest --test-dir build -R starting_base --output-on-failure` for the focused check. It compares normal and planned starts, verifies room placement and immediate availability, checks ordinary construction and lab work, and loads a saved custom base. To check the UI, start a campaign, try both layout modes and all navigation actions, then save and reopen the campaign. Repeat with the option off. Run `clang-format-18` on changed C++ files before review.

## Known limitations

- The planner applies at campaign creation. Existing saves keep their saved layout.
- The building defines the grid and access lift. Players can move rooms within that grid. Layout may affect the route a hostile unit takes in a base defense.
- A location category is disabled if the loaded data has no eligible building for it. Very complex modded grids can exceed the bounded search. Mods can change the set of available rooms or buildings.
- The Russian messages use the `openapoc` Gettext domain. Use the catalog for this version together with a compatible localization mod for wider game translation.
