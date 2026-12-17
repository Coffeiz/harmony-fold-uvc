# Development entry points

[中文](README.md)

## Collaboration and main branch sync

This example uses `origin` for your fork and `upstream` for the original project. Substitute your actual remote names. After an upstream merge and before new work, confirm a clean checkout and verify both remotes. Stop at the first failure. Inspect divergent commits before proceeding and never force a sync.

```sh
git status -sb
git remote -v
git fetch upstream main
git push origin refs/remotes/upstream/main:refs/heads/main
git fetch origin main
git switch main
git merge --ff-only origin/main
git rev-parse upstream/main origin/main main
```

Check that all three SHAs match before branching from `upstream/main`. The push above only fast-forwards the fork’s main branch. Push development commits to a feature branch on your fork and open a PR against the original project’s `main`. Fork CI provides early feedback. Upstream owns acceptance and releases.

## Rust host scaffold

Run from the repository root with Rust 1.85+, rustfmt, Clippy and a C++17 compiler. The static linking example targets macOS.

```sh
cargo fmt --all --check
cargo clippy --workspace --all-targets --locked -- -D warnings
cargo test --workspace --locked
cargo build --workspace --locked
clang++ -std=c++17 -Ipackages/harmony-ffi/include packages/harmony-ffi/tests/abi_smoke.cpp target/debug/libharmony_ffi.a -o target/abi-smoke
target/abi-smoke
```

Exit code 0 confirms the C++ call through harmony-ffi and engine to uvc-core returns 4,147,200 bytes for a packed 1920×1080 YUY2 frame and zero for odd widths. This does not test HarmonyOS cross-compilation, authorization or display.

## App branch

Check `git status -sb` and `git branch -avv` before choosing a base. Start portable changes from main. For app experiments inspect the reviewed app snapshot without changing the checkout.

```sh
git show 2c0c77a:apps/fold-uvc-monitor/README.md
git diff main 2c0c77a -- packages/uvc-core
```

Use an isolated topic branch for device work. Record the application SHA and any governance changes carried over from main. Open `apps/fold-uvc-monitor` in DevEco Studio on a checkout containing the app. Keep SDK paths and signing material local.

Follow the [CLI guide](../../apps/uvc-probe-cli/README.en.md) for host diagnostics and the [test guide](../testing/README.en.md) for CI equivalents. Record build recipes here only after reproducing them.
