# Releases, versions and the build pipeline

This page is for maintainers and contributors. Users only need to download an archive from the
[Releases page](https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/releases) and run it; see
[Starting the simulator](../README.md#starting-the-simulator).

Everything is built by one GitHub Actions workflow, [`.github/workflows/ci.yml`](../.github/workflows/ci.yml). It lints, builds
and tests the orchestrator (on Linux and Windows), every image, the Godot display bridge and the display app, runs the
end-to-end smoke test, and packages the archives. A release, and every push to `main`, runs the whole pipeline. A pull request runs only the parts
whose inputs it changes (see [What a pull request runs](#what-a-pull-request-runs)).

## What a build produces

| Trigger | Version (`astrosim --version`) | Image tags pushed | Archive label | Published to |
|-|-|-|-|-|
| Pull request | `pr<N>-<sha7>` | none (built only) | `dev-<sha7>` | workflow artifact (7 days) |
| Push to `main` | `nightly-<YYYYMMDD>-<sha7>` | `sha-<sha7>`, then `main` once the checks pass | `nightly` | workflow artifact, and the `nightly` prerelease |
| Tag `vX.Y.Z` | `X.Y.Z` | `sha-<sha7>`, then `X.Y.Z`, `X.Y` and `latest` | `X.Y.Z` | a GitHub Release, with generated notes |
| Tag `vX.Y.Z-pre` | `X.Y.Z-pre` | `sha-<sha7>`, then `X.Y.Z-pre` (no `X.Y`, no `latest`) | `X.Y.Z-pre` | a GitHub prerelease |
| Manual run | `dev-<sha7>` | none | `dev-<sha7>` | workflow artifact |

The rules live in [`tools/ci/version.sh`](../tools/ci/version.sh), which you can run by hand with the same environment variables
to see what a tag or push would produce. A tag that starts with `v` but is not SemVer (`vbad`, `v1.2`, `v1.2.3+meta`) is
rejected, so a typo cannot publish anything.

There are two sets of archives, each for `linux-amd64` (`.tar.gz`) and `windows-amd64` (`.zip`):

| Archive | Its one folder | What is in it | Packed by |
|-|-|-|-|
| `astrosim-<label>-...` | `astrosim-<label>/` | the `astrosim` program, `README.md`, `LICENSE` | [`tools/package.sh`](../tools/package.sh) |
| `astrosim-display-<label>-...` | `astrosim-display-<label>/` | the [display app](../display/app/README.md) with its add-on library, `README.md`, `LICENSE`, `THIRD_PARTY_LICENSES.md` | [`display/tools/package.sh`](../display/tools/package.sh) |

Both scripts pack reproducibly: packing the same files twice gives the same bytes. The nightly prerelease and releases carry
all four archives and one `SHA256SUMS` file that covers them (`sha256sum -c --ignore-missing SHA256SUMS` checks the ones you
downloaded). Pull requests and manual runs keep them as workflow artifacts instead: `archives` (the `astrosim` program, with
its own `SHA256SUMS`) and `display-app`. The Godot add-on on its own is the `display-addon` artifact; it is not on the
Releases page.

### The images

The three images are published to the GitHub Container Registry as
`ghcr.io/flpoly-jetson-one-aerial-policing/astrosim-engine`, `.../astrosim-fc` and `.../astrosim-state`.

| Tag | Meaning |
|-|-|
| `sha-<sha7>` | the exact commit. Pushed first, before any check beyond the image's own unit tests. Kept forever |
| `main` | the latest commit on `main` that passed every check |
| `X.Y.Z` | that release (or prerelease, for `X.Y.Z-rc.1` and similar) |
| `X.Y` | the newest stable release of that minor version |
| `latest` | the newest stable release |
| `buildcache` | BuildKit's layer cache, used to make builds faster. Not an image to run |

Images are built once. The extra tags are added by retagging the image that was tested (`docker buildx imagetools create`), never
by rebuilding it.

A release or nightly `astrosim` has its own image tag built in (`X.Y.Z` for a release, `sha-<sha7>` for a nightly), so it always
downloads exactly the images it was tested with, the first time it runs. A binary built on a pull request or on your own machine
uses the local images `astrosim-engine`, `astrosim-fc` and `astrosim-state` and never downloads anything.

## Versioning

**There are no tagged releases until the MVP is reached.** Until then, the nightly prerelease is the only published build,
so don't push a `v*` tag before the maintainers agree the MVP is done.

AstroSim uses [Semantic Versioning](https://semver.org/), starting at **v0.1.0** for the MVP. Before 1.0, a
new minor version (`0.2.0`) brings features and a patch version (`0.1.1`) brings fixes only. Use a prerelease suffix such as
`-rc.1` for a dry run: it gets a prerelease with its own assets and image tag, and does not touch `latest` or `X.Y`.

## Cutting a release

1. Make sure `main` has everything the release needs, and that its last CI run is green.
2. Create an annotated tag on the commit, and push it:

   ```
   git switch main && git pull
   git tag -a v0.1.0 -m "AstroSim 0.1.0"
   git push origin v0.1.0
   ```

   For a dry run use a prerelease tag, `v0.1.0-rc.1`.
3. Watch the **CI** run for the tag in the Actions tab. When every check, the image download test and the retagging have
   passed, the **release** job creates the GitHub Release with the archives and `SHA256SUMS`, and release notes generated from
   the merged pull requests.
4. Download an archive on a clean machine and run it, to check the user's view.

If a run fails after the tag is pushed (for example a flaky check), fix `main` and re-run the failed jobs, or make the next
version. Tags that start with `v` cannot be moved or deleted once pushed (see the rulesets below), so do not reuse one.

If somebody creates the release by hand in the GitHub web page first, the workflow notices it and only uploads the archives to it.

## The nightly prerelease

Every push to `main` that passes all checks refreshes one **prerelease** called `nightly`. The `nightly` tag moves to that
commit and the archives are replaced, under stable names (`astrosim-nightly-linux-amd64.tar.gz`,
`astrosim-display-nightly-linux-amd64.tar.gz`, and so on). Its notes say
which commit it was built from. It is for trying the latest work, is not a supported release, and is never marked as the
latest release. A nightly `astrosim` downloads the `sha-<sha7>` images of its own commit.

## One-time GitHub settings

These are done once by a repository admin, after the pipeline has run for the first time. Nothing here is applied by merging a
pull request.

1. **Check the first publish of `astrosim-state`.** The `astrosim-state` package first appears when the first push to `main` after
   the state API landed publishes it. Packages in this organisation are public by default, so nothing needs to be changed. If the
   **smoke-pull** job fails with an anonymous-pull refusal, that is the check working: look at the package's visibility.
2. **Create the `maintainers` team** (see [CODEOWNERS](../.github/CODEOWNERS)) and give it *maintain* access to the repository.
   Pull requests need one approval from a code owner.
3. **Apply the rulesets** in [`.github/rulesets/`](../.github/rulesets/README.md). It lists which are updated and which are new, and the
   `gh api` commands. Apply `main-ci-green` once the workflow has run, so the required check names exist.
4. **Allow only merge commits** in the repository settings, and turn on the *Update branch* button. The rulesets' README has the
   one `gh api` command for this.
5. Leave the default workflow token permissions on *read*. Each job asks for the extra access it needs.

## Contributing: keeping your branch up to date

- **Merge `main` into your branch, never rebase.** When `main` has moved and the pull request says the branch is out of date,
  press **Update branch** on the pull request, or run:

  ```
  git fetch origin
  git merge origin/main
  ```

  Resolve any conflicts in your branch and push. Do not rebase or force-push a branch that others have reviewed: it throws away
  their approvals and their comments.
- **Pull requests are merged with a merge commit.** Squash and rebase merging are turned off.
- **A pull request needs 2 approvals, at least one from a maintainer** (a code owner). A new push after an approval needs a fresh
  approval, and the last person to push cannot be the one who approves. Every review conversation must be resolved.
- **CI must be green and the branch must be up to date with `main`** before it can merge. After you update the branch, CI runs
  again on the combined code, so `main` only ever receives a commit that was tested against the current `main`.
- Commits follow [AGENTS.md](../AGENTS.md): `<branch-name>: <Imperative summary ending with a period.>`.

## What a pull request runs

The **changes** job (`tools/ci/changes.sh`) compares a pull request with the base branch and picks the parts it needs:

| Part | Jobs | Runs when the pull request changes |
|-|-|-|
| Always | `meta`, `changes`, `lint`, `stateapi-codegen` | anything |
| Display | `display-build`, `display-live`, `display-windows-build`, `display-package`, `display-app`, `display-app-windows`, `display-app-package` | `display/`, `shared/`, `stateapi-container/`, `tools/ci/` or `.github/workflows/` |
| Core | `orchestrator`, `orchestrator-windows`, `images-build`, `smoke`, `smoke-docker`, `package` | anything outside `display/` and `docs/` |

A job skipped this way passes as a required check. If the script cannot tell what changed, it runs everything. The required
checks `display`, `display-windows`, `images (engine)`, `images (fc)` and `images (state)` are gate jobs: each passes when all
the matrix legs it watches (one per Godot template, or one per image) passed, or when they were skipped because nothing they build
from changed. A matrix job needs a gate to be a required check, because GitHub never reports the names of its legs when it is skipped.
`display-live`, `display-app` and `display-app-windows` are required checks too. They need no gate, because none is a matrix.
The full list is in the [rulesets' README](../.github/rulesets/README.md).

The display jobs run in this order:

- `display-build` and `display-windows-build` build the add-on, once for debug and once for release.
- `display-live` tests the add-on against a real state API, and `display-package` zips it.
- `display-app` puts the add-on into `display/app`, runs the app's tests with Godot 4.7.2, exports it for Linux and Windows,
  and checks that the exported Linux app starts. `display-app-windows` checks the same for the Windows app.
- `display-app-package` packs the display archives.

Nothing is promoted or published unless `display-app-package` passed, so a broken display blocks a release.

The display jobs cache their CMake build tree, because compiling godot-cpp takes about 15 minutes on a runner. The cache key
is the preset, the toolchain (runner image, CMake, compiler) and the files that pin godot-cpp and its flags
(`display/gdextension/cmake/extension.cmake`, `CMakePresets.json`). A restored tree rebuilds only what changed. To force a
clean build, delete the `display-*` entries under **Actions > Caches**. The `display-app` job also caches Godot's export
templates, keyed on the version and `tools/ci/godot.sh`.

## Checking the workflow locally

You cannot run the whole workflow outside GitHub, but its parts run on a developer machine:

- `tools/lint.sh` runs the same lint checks, in the same container.
- `orchestrator/build.sh --test` and `orchestrator/build.sh` run the orchestrator tests and builds.
- `tools/ci/changes.sh` prints what a pull request would run. It reads the merge commit GitHub builds, so make one: run
  `git switch --detach origin/main && git merge --no-ff --no-edit <branch>`, then
  `GITHUB_EVENT_NAME=pull_request tools/ci/changes.sh`, then `git switch -` to go back.
- `tools/ci/version.sh` and `tools/package.sh` are plain bash scripts. Try them with `GITHUB_EVENT_NAME=push
  GITHUB_REF=refs/tags/v0.1.0 GITHUB_SHA=$(git rev-parse HEAD) tools/ci/version.sh`.
- `tools/ci/godot.sh <version> <dest-dir>` downloads and verifies the pinned Godot that CI uses (`4.5` or `4.7.2`), on
  Linux. `tools/ci/godot-run.sh <command>` runs a Godot command and fails it on a script error. The display app's
  [test and export commands](../display/app/README.md#running-the-tests) are the ones CI runs, and
  `display/tools/package.sh <label> <export-dir> <out-dir>` packs the exports.
- `orchestrator/scripts/smoke.sh` is the end-to-end test; see [orchestrator/README.md](../orchestrator/README.md).
