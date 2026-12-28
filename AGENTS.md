# reHT2 agent guide

Speak Russian with the project owner. Write player documentation and development reports in Russian. Keep agent instructions in English.

## Working on this repository

- Start with `git status --short --branch`. Preserve the owner's changes. Work on a separate branch in small commits that can be tested independently. Keep changes local until the owner authorizes publication.
- Read the [build instructions](README.md) and the [Enhanced integration notes](docs/ENHANCED.md). Use the [latest preflight report](docs/PREFLIGHT.md) to identify the builds, inputs and limitations behind recorded results.
- Group related changes by the state they share. Where applicable, exercise the input, world transition, money or inventory change, display and save/load path together. Reuse an initial state and vary the action at the decision point.
- Run the affected tests first. Reserve long trips, full cross-platform runs and packaging checks for acceptance. Report what actually ran, which targets only compiled, what failed and what remains untested.

## Game data stays outside Git and GitHub

**Keep every game asset and resource pack out of Git and GitHub, including Harbor, Parcel and other project-created packs.** This applies to Steam, GOG, CD, third-party and synthetic data, both before and after conversion. Never include these files in commits, history, release archives, GitHub Releases, Actions artifacts or Pages. Distribute resource packs separately outside GitHub.

- Android APKs are for local use only. Do not build APKs in GitHub Actions or as part of release preparation. Never upload an APK to GitHub Releases, Actions artifacts or Pages, either directly or inside an archive. This also applies to an APK verified to contain no game data. Keep the local build and import scripts available in the source tree.
- Track the engine, importers, generators, schemas and tests. Generate fixtures in temporary directories. The [test driver generator](engine/tools/harness/run.py) belongs in source control. Its generated `truck.ini` stays local.
- Treat installations, disc images and imported objects as read-only inputs. Use [import_game.py](tools/import_game.py) or the launcher to import into a new local directory. Keep packs in ignored directories such as `.local/sets/` or `sets/`. Keep profiles, saves, caches and settings separate from both the inputs and the engine.
- Keep personal paths, messages, credentials, dumps, game screenshots, audio, private tables and raw traces out of version control. Store local observations in `.local/`. Commit only reviewed, sanitized reports, hashes and measurements. Follow [PROVENANCE.md](PROVENANCE.md) and [the publication guide](docs/PUBLISHING.md). Preserve upstream notices and the licenses shipped with dependencies.
- Check staged paths and the history of the exact branch intended for publication. Removing a file in a later commit leaves earlier copies reachable. Do not publish old development branches or tags together with the release branch.

## Runtime and resource boundaries

- Build the C++17 game and standalone launcher with CMake. The [game entry point](apps/game.cpp) uses the in-tree Enhanced implementation in `engine/`. Keep a single gameplay path for Steam, GOG, CD, Harbor, independent packs and headless runs. A pack supplies data, never a separate driving, traffic or economy implementation.
- Keep the simulation clock and random state under session control. Isolate rendering, sound, input, storage and OS integration. Preserve x86, x86-64, ARMv7 and ARM64 support. Keep the portable GLES 2.0 path and capability checks. Verify the actual graphics backend before reporting support. Justify new mandatory dependencies with measurements.
- Separate source records, import codecs, runtime objects and device formats. Validate widths, byte order, bounds, overflow and ownership. Keep source paths, retail identifiers and legacy binary decoding at the import boundary. Follow the [v3 format](docs/COMPILED_SETS.md). A mounted pack must work without the original installation. Reject missing or corrupt resources without searching adjacent installations.
- Preserve the exact selected pack, version and profile across launches. Keep Steam imports by BuildID. Test selection, cancellation, rollback, ambiguous IDs and a missing pinned build. Never silently substitute another build or mix editions.
- [Harbor](docs/HARBOR.md) currently uses original world and model data when generating the pack. Distinguish running the finished pack independently from producing all of its assets independently.
- Keep the historical simulator and research tools behind `REHT2_ENHANCED=OFF`. The normal game build must not link the archived simulator. Preserve layer checks in [CheckCore.cmake](cmake/CheckCore.cmake).

## Build and test the current game

Use CMake 3.21 or later, a C/C++17 toolchain and Python 3.9 or later for import and tests. From the repository root, use the same preset for configure, build and test.

```sh
cmake --preset enhanced -DKING_TEST_HARNESS=OFF
cmake --build --preset enhanced --parallel 8
ctest --preset enhanced --output-on-failure --no-tests=error
cmake --install build/Linux/enhanced --component Engine --prefix build/installed
python3 tests/launcher.py build/installed/bin/reht2_launcher
```

- On Windows use `enhanced-x64` or `enhanced-x86`. Install from `build/Windows/<preset>` with `--config Release`. Keep `reht2` and `reht2_launcher` together in `bin/`.
- For Linux without a display server use the offscreen configuration in [CI](.github/workflows/headless.yml). Use `enhanced-armhf` and `enhanced-arm64` with the respective cross toolchains and QEMU. Record emulator and hardware results separately.
- The default CI tests must run without a game installation, local packs or other project checkouts. Test the installed programs from a clean directory as well as the build tree. Compare the contents of the Engine installation with the intended distribution.

For optional local acceptance, substitute the executable, launcher and catalog paths for `EXE`, `LAUNCHER` and `SETS`. Use only the editions present. The following example assumes a single Steam build, GOG and a separate local Harbor pack.

```sh
python tests/launcher.py LAUNCHER --sets SETS --sets sets --set steam --set gog --set harbor
python tests/enhanced.py EXE --originals SETS --edition steam --edition gog --harbor-root sets --edition harbor
python tests/compiled.py EXE SETS steam
python tests/compiled.py EXE SETS gog
```

- Use `--edition cd` with a complete CD import. Use `--probe-cd` only for the known incomplete fixture. A diagnostic check does not demonstrate a playable CD installation.
- On Linux add `--strace strace` to [compiled.py](tests/compiled.py) to check file access. Use `--reference` for [v2/v3 comparisons](docs/COMPILED_TESTS.md) with a compatible v2 catalog.
- For scripted graphics tests configure a separate build directory with `-DKING_TEST_HARNESS=ON`. Use `tests/enhanced.py --drive gl` or `--drive d3d11` and [harbor.py](tests/harbor.py) for the driving and traffic comparison. Keep this option off in distributed builds.
- For a truck launch comparison use [compare_enhanced_start.py](research/compare_enhanced_start.py) with Pillow and the [REF0 protocol](coverage/REF0.md). Verify the selected vehicle, transmission, mode, initial HUD and timing. A peak speed inside an empirical range does not establish shift timing or full scenario compatibility.

## Evidence and the compatibility matrix

- Keep behavior, format support and platform results separate. Identify edition, pack version, build, platform, mode, inputs and reference for each comparison. Record Steam and GOG independently. Equal in-engine state hashes across packs test consistency. Only independent observations can establish agreement with the original.
- Use [key_checks.tsv](site/key_checks.tsv) and [enhanced.tsv](coverage/enhanced.tsv) for current behavior. Keep the progress bar tied to fully verified current scenarios. Preserve archived scenario IDs, run IDs, signatures, tolerances and reference measurements. Never promote an archived result, a successful import, one matching screen region or a passing internal test to a full match.
- When editing [results.tsv](coverage/results.tsv), check [scenarios.tsv](coverage/scenarios.tsv), [differences.tsv](coverage/differences.tsv) and [confirmed.tsv](coverage/confirmed.tsv). Review the [evidence rules](coverage/EVIDENCE.md) and the [case index](coverage/CASES.md) before adding IDs.
- Reuse existing observations. If new original runs are necessary, use isolated copies and the documented Podman/Wine/Xvfb setup. Keep raw observations in `.local/ref0/`. Preserve earlier series, verify input hashes and controls, and document regressions without tuning tolerances to force a pass.

## Publication checks

Run from a full clone of the proposed branch. For data or publication changes also pass `--against DIR` to `tools/check_public.py` once per available installation or local pack directory. That check detects exact copies, including renamed and deleted files. Review generated content and embedded data separately.

```sh
python tools/build_site.py --check
python tools/build_site.py
python tools/check_public.py
python -m unittest discover -s research -p test_publication.py
node --check site/board.js
node --check site/archive.js
```

For the wider audit run `python -m unittest discover -s research`, `python research/quick_coverage.py --audit-all --matrix` and `cmake -P cmake/CheckCore.cmake`. The report audit checks stored evidence and does not replay the game.

Only `.local/pages/` goes to Pages. Use `python tools/build_site.py --archive` for the separate historical site. The ZIP produced by `tools/check_public.py --archive` omits `engine/`. A buildable source archive needs the complete reviewed tree. Verify the final revision, package contents, checksums and launch from unpacked archives before publishing.

## Historical tools and targeted regression tests

Use [the historical coverage guide](coverage/README.md), [gameplay notes](docs/LOGIC.md) and the relevant subsystem protocol. Keep historical fixtures and save versions readable. Do not link tools or private reference material from `.refs/` into the build. Keep the revisions in [refs.json](research/refs.json) pinned. Pass local paths through `HT2_STEAM`, `HT2_GOG` and `RIGNROLL` when required.

- Start with `python research/quick_coverage.py --dev --case HITCH`, replacing `HITCH` with the affected group. Repeat `--case` for related groups. For an existing tree use `--build DIR` and add `--compile` when its sources change. See [atomic testing](coverage/ATOMIC.md) for `--check-index` and acceptance runs.
- Preserve [flat-v1](docs/P3.md), [passage-v1](docs/P5.md), [courier-v1](docs/P6.md) and recorded input profiles. Version changed rules explicitly. Check save exchange across platforms, including control state at resume. Compare exact events separately from numeric results with documented tolerances.
- Keep TECH record offsets distinct from logical vehicle fields. The historical `tech2416-way1` key covers only TECH and WAY. A road file count is not a map count. Avoid assumptions that every road has matching terrain or that nearby endpoints connect.

| Area | Protocols |
|---|---|
| Input, drivetrain and contacts | [Steering](coverage/STEERING.md), [wheels](coverage/WHEELS.md), [gearbox](coverage/ONBOARD.md), [devices](coverage/DEVICES.md) |
| Freight and careers | [Orders](coverage/ORDERS.md), [hitch](coverage/HITCH.md), [fleet](coverage/POPULATION.md), [competition](coverage/COMPETITION.md) |
| Journeys and handovers | [Journey](coverage/JOURNEY.md), [relay](coverage/RELAY.md), [trailers](coverage/TAIL.md), [crossing](coverage/CROSSING.md) |
| Navigation, traffic and multiplayer | [Navigation](coverage/NAVIGATION.md), [traffic](coverage/TRAFFIC.md), [pursuit](coverage/PURSUIT.md), [sport](coverage/SPORT.md) |
| Presentation | [HUD](coverage/HUD.md), [display](coverage/DISPLAY.md), [menu](coverage/MENU.md), [sound](coverage/SOUND.md), [video](coverage/VIDEO.md) |
