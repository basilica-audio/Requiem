# Requiem — cinematic convolution reverb (space)

Per-repo working memory for Claude Code sessions on this plugin. Part of the **Basilica Audio** plugin suite — sacred-architecture DSP for heavy music (`github.com/basilica-audio`).

## What this is
Requiem is the "cinematic convolution reverb (space)" member of the suite. AU / VST3 / Standalone, JUCE 8.

## Status (v0.5.0 released; main is ahead)
Procedural IR generator (density-buildup early reflections, multiband decay), three engine modes (Classic Convolution, Hybrid Tail, Tail Bloom), preset system with factory presets, German frame-string localisation, and the custom GUI. Releases are signed and notarized on macOS. About 160 Catch2 test cases under `tests/` (sample-rate sweeps, bus layouts, long-run NaN/Inf stability, user-IR validation, concurrency/re-prepare). CI: macOS universal + Windows Release, pluginval strictness 10 and auval. Open work lives in GitHub milestones/issues; `CHANGELOG.md` `[Unreleased]` marks sound-changing fixes that wait for a listening sign-off before release.

## DSP
See `docs/architecture.md` (authoritative) and `docs/manual.md`. Summary:
- Signal flow: input -> Pre-Delay -> wet engine (Classic: `MorphingConvolution`; Hybrid/Bloom: convolution plus `FdnTail`) -> Modulation -> Width (M/S) -> Dry/Wet (latency-compensated) -> Output. Reported latency is 0 in every mode.
- `ReverbIR::generateProceduralImpulseResponse()` is pure and stateless. IR generation and user-IR decoding/resampling happen on the "Requiem IR Render" thread; results reach the audio thread through SpinLock-guarded slots. `juce::dsp::Convolution::loadImpulseResponse()` is only called from the audio thread, per JUCE's threading contract.
- Parameter changes only write atomics from `processBlock`; the audio thread never allocates, locks (beyond the SpinLock hand-off) or touches files.
- User IR files are bounded before decoding and conformed to the host rate off the audio thread; procedural-only parameters have no effect while a user IR is active.
- Non-finite input is scrubbed at engine entry (`NonFiniteGuard.h`).
- `juce::dsp::Gain` defaults to a linear gain of 0; the engine constructor sets unity, the processor then sets the Output parameter.

## Presets
`src/presets/` (PresetManager/PresetBar/Localisation) implements the suite-wide M2 preset system (`.scaffold/specs/preset-system-m2.md`), ported verbatim from `basilica-audio/nave`. 11 factory presets ship under `presets/factory/*.json` (see `docs/presets.md`); user presets live at `~/Library/Audio/Presets/Basilica Audio/Requiem/` (macOS) / `%APPDATA%/Basilica Audio/Requiem/Presets/` (Windows). German frame-string localisation via `resources/i18n/de.txt`; parameter names/units are never translated.

## Build & test
```sh
export CPM_SOURCE_CACHE="$HOME/.cache/CPM"      # shared JUCE 8.0.18-security + Catch2 cache
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build --target Tests Requiem_Standalone --parallel 4
ctest --test-dir build --output-on-failure
```
Release/universal + pluginval + auval run in CI, not locally.

## Conventions & guardrails
- JUCE 8.0.18-security via CPM · C++20 · AGPLv3 · Pamplejuce `SharedCode` pattern · manufacturer `Yvsv`, plugin code `Rqem`, `com.yvesvogl.requiem`.
- **Real-time safety:** no alloc/lock/file-IO/logging on the audio thread; allocate in `prepareToPlay`; `reset()` clears all state; `ScopedNoDenormals`; smoothed params; report latency via `setLatencySamples` where the chain adds any.
- **DryWetMixer gotcha (JUCE 8.0.x):** prime `setWetMixProportion(mix)` before `reset()` in `prepare()` (else it ramps from 100% wet). See sibling `overture`.
- **`main` is protected** — no direct commits; feature branch + PR, green CI required (Conventional Commits). New DSP needs tests (null/reference, NaN/Inf sweep, state round-trip, latency).

## Roadmap
GitHub milestones (M1 DSP & tests · M2 presets/state · M3 GUI & a11y · M4 release/signing/v1.0.0) + issues. Read with `gh issue list --repo basilica-audio/requiem`.

## Suite context
Style references: sibling `basilica-audio/overture` and `basilica-audio/crypta`. The suite: overture, tenebrae, nave, silentium, requiem, seraph, aureate, firmament, triptych, apotheosis, crypta.
