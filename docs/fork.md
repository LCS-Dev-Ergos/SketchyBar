# Fork workflow

`LCS-Dev-Ergos/SketchyBar` carries fixes and tooling on top of
`FelixKratz/SketchyBar`, following the same process as the LCS-Dev-Ergos yabai
fork.

## Branches

- `master` mirrors upstream `master` and only fast-forwards. Nothing is
  committed to it directly.
- `dev` is the default branch and holds all fork work. Changes land as atomic
  commits; changes to upstream files stay small and fork additions live in
  their own files (`src/display_*`, `src/core/bar_level.h`, `tests/`, `tools/`,
  `docs/`, `.vscode/`, CMake files).
- The local clone names the fork `origin` and upstream `upstream`, with
  pushing to upstream disabled.

## Source layout

Upstream keeps its sources directly in `src/`. This fork sorts them into layers,
and a file includes only headers of its own folder and of those listed before
it. `tools/check-layers.sh` checks this, also as a CTest test.

| Folder       | Contents                                                       |
| ------------ | -------------------------------------------------------------- |
| `base/`      | Strings, tokens, environment variables, masks, the event queue interface |
| `platform/`  | WindowServer: displays, spaces, windows, surfaces, layers      |
| `ipc/`       | Mach transport, validation of messages, scripts                |
| `render/`    | Text, images, backgrounds, colors, graphs, sliders, animations |
| `providers/` | System sources that post events: volume, power, media, mouse   |
| `core/`      | The bar manager, bars, items, groups, popups, reload           |
| `protocol/`  | Splitting client messages into requests and applying them      |

`src/event.c` handles the events of all layers and `src/sketchybar.c` starts
them. A lower layer that has to tell a higher one something sets a flag or calls
a function that the higher one registered, as the animator does. Git follows the
moved files when it merges an upstream release; a file that upstream adds has to
be placed by hand.

## Upstream releases

`.github/workflows/sync-upstream.yml` runs on the 1st and 15th of each month and on demand. When
upstream publishes a release that `master` does not contain yet, it
fast-forwards `master` to upstream, copies the upstream tags and opens a pull
request from `master` into `dev`. Resolve conflicts with fork changes in that
pull request. The pull request step needs "Allow GitHub Actions to create and
approve pull requests" in the repository's Actions settings.

Upstream tags are mirrored into the fork. Local clones with
`fetch.pruneTags` enabled delete tags the fork lacks, so push new upstream
tags to the fork before fetching it.

## Releases

Fork releases are annotated tags named `v<upstream version>-lcs.<n>` on `dev`,
for example `v2.24.0-lcs.1`, counting from 1 again after each upstream
release. Pushing the tag runs `.github/workflows/ci.yml`, which builds the
universal binary, signs it with the self-signed `sketchybar-lcs-dev`
certificate, runs the tests and publishes `sketchybar-<tag>.tar.gz`
(`archive/bin/sketchybar`, `archive/LICENSE.md`). The release notes give its
SHA-256, its Nix hash and the designated requirement of the binary.

```sh
git tag -a v2.24.0-lcs.2 -m "<One-sentence summary of the changes.>"
git push origin v2.24.0-lcs.2
```

The certificate and its password are the repository secrets
`SKETCHYBAR_SIGNING_P12` (base64) and `SKETCHYBAR_SIGNING_P12_PASSWORD`. It is
valid until 2036 and separate from the yabai fork's certificate.

A package definition pins a release by its version and Nix hash, both from the
release notes.

## Documents

The fork accepts `--bar native_menu_switch=on` for an auto-hidden macOS menu
bar on a built-in display. With `topmost=window`, SketchyBar receives ordinary
clicks in the menu-bar strip; reaching the top 8 points reveals the native
bar. Moving below the strip for 200 ms restores SketchyBar, except while a
native menu popup is open. External displays retain their configured window
level. The switch is off by default and changes window levels without
recreating the bar.

- [testing.md](testing.md): presets, tests, fuzzing and live checks.
