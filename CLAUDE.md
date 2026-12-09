# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## What this is

An audio-only Android demo app for the legacy standalone WebRTC voice engine (stable r5300). Mic → APM → codec → raw UDP loopback (default `127.0.0.1:11113`) → NetEQ → speaker. No video, no third_party checkout — the Gradle + CMake build compiles a hand-picked audio closure of the webrtc sources, vendored at `app/src/main/cpp/webrtc/` (copied from the parent tree at `../../../../`, so the app is self-contained), with NDK r26d. It is a modernized subset of `../media_demo` (whose GYP/Ant build no longer works).

`audio_demo_architecture.md` in this directory is the deep reference (class tables, sequence diagrams, troubleshooting matrix). This file covers what you need to work here day-to-day; the repo-root `CLAUDE.md` covers the surrounding webrtc tree.

## Build and run

```bash
./gradlew assembleDebug        # AGP 8.5 / Gradle 8.7 / NDK r26d / CMake 3.22.1
adb install -r app/build/outputs/apk/debug/app-debug.apk
```

- SDK path lives in `local.properties` (`sdk.dir=/home/mi/Android/Sdk`); NDK path is hardcoded as `ndkPath` in `app/build.gradle` (`/home/mi/Android/android-ndk-r26d`). Both are machine-specific — adjust if the checkout moves.
- Only `arm64-v8a` is built. Zero Java dependencies (no androidx). minSdk 21, compileSdk 35.
- Native-only iteration, bypassing Gradle (much faster for C++ changes):

```bash
cmake -S app/src/main/cpp -B /tmp/audiocmake \
  -DCMAKE_TOOLCHAIN_FILE=/home/mi/Android/android-ndk-r26d/build/cmake/android.toolchain.cmake \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-21
cmake --build /tmp/audiocmake -j20
```

There is no test suite. Verification is manual: run the app, press StartCall, and hear yourself with ~100–300 ms delay on the loopback. Debug output is logcat:

```bash
adb logcat -s WEBRTC AudioEngine WEBRTC-NATIVE   # native trace / Java state machine / JNI asserts
```

## Architecture

Four layers, wired tightly together — read across them, not within one:

1. **Java UI/state** (`app/src/main/java/org/webrtc/zerochat/`): `AudioDemoActivity` (single screen) → `AudioEngine` (call state machine: `init/start/stop/dispose`, codec/APM/port setters, headset routing, RTP dump) → `VoiceEngine`/`CodecInst` (thin mirrors of the native VoE API).
2. **JNI** (`app/src/main/cpp/jni/`): a patched copy of `media_demo/jni`. `on_load.cc` registers Android context objects and turns on full logcat trace; `voice_engine_jni.cc` holds the `VoE*` interfaces and one bare-UDP `TransportImpl` per channel; `jni_helpers.*` provides `CHECK` macros and class registration.
3. **Native engine**: the CMake source list in `app/src/main/cpp/CMakeLists.txt` is the authoritative map of the audio closure — `voice_engine/` on top of `audio_device` (OpenSL ES), `audio_processing` (AECM/NS/AGC/HPF), `audio_coding` (ACM1 + legacy NetEQ, ACM2 + neteq4), `rtp_rtcp`, `test/channel_transport` (POSIX UDP). It compiles most of the tree's `modules/` minus everything video.
4. **Vendored WebRTC sources** at `app/src/main/cpp/webrtc/` — the build closure (listed sources + transitively needed headers) copied from the parent tree at `../../../../`, with the fixes below baked in. `vendor_webrtc.py` (this directory) reproduces/refreshes the copy; it wipes `cpp/webrtc/` and re-copies from the parent tree.

### Contract between Java and JNI (breaks silently if changed)

- Native exports use the `JOWW` macro → JNI names are `Java_org_webrtc_zerochat_*`. Renaming Java classes/methods in `org.webrtc.zerochat` requires matching native changes.
- The three classes in `org.webrtc/voiceengine/` (`WebRtcAudioRecord`, `WebRtcAudioTrack`, `AudioManagerAndroid`) are looked up by literal `FindClass` strings from native code — that package name is fixed.
- `CodecInst.getCodec()` allocates a new native object every call; it must be `dispose()`d after use.
- `NativeWebRtcContextRegistry.register(Context)` / `unRegister()` bookend engine lifetime (audio device JNI needs the Android Context).

### CMake invariants

- `app/src/main/cpp/CMakeLists.txt` lists sources **explicitly** (the tree's `Android.mk` files are unusable); only a few homogeneous C dirs are globbed. Adding a symbol to WebRTC code does nothing until its `.cc` is added here — and if the file isn't vendored in `app/src/main/cpp/webrtc/` yet, copy it there first (or re-run `vendor_webrtc.py`).
- Required defines: `WEBRTC_ANDROID_OPENSLES`, `WEBRTC_NS_FLOAT`, and critically `NETEQ_VOICEENGINE_CODECS` (without it `VoEBase::CreateChannel` fails with a `setVADinstance` trace). Deliberately absent: `WEBRTC_MODULE_UTILITY_VIDEO`, `WEBRTC_AUDIOPROC_DEBUG_DUMP`, `WEBRTC_CODEC_OPUS*` — the tree lacks libyuv/libvpx/protobuf/libopus, and `acm_opus.cc` et al. compile as stubs.
- CMake force-includes `string.h`/`unistd.h` (C) and `cstring` (C++) for all files — 2013-era C relies on implicit declarations that clang 15 rejects. Don't "fix" individual files for this.
- Assembly, NEON/SSE intrinsics, and `*_mips.c` are excluded; generic C fallbacks are used on every ABI.

## Source patches (baked into the vendored copies)

Three small patches to webrtc sources that the app depends on. They are baked into the vendored copies under `app/src/main/cpp/webrtc/`; the same patches still sit uncommitted in the parent tree's working copy — keep both in sync when touching these files (and note `vendor_webrtc.py` re-copies from the parent tree, so refresh it there first):

- `modules/audio_device/android/low_latency_event_posix.cc` — `ReadFd` sized its buffer with `sizeof(message_id)` (the *pointer*, 8 bytes on LP64) while `WriteFd` writes two ints; this broke the event protocol and asserted in the OpenSL play thread. Now `sizeof(*message_id)`.
- `modules/audio_device/android/single_rw_fifo.cc` — added the `__aarch64__` `MemoryBarrier` (`dmb ish`).
- `typedefs.h` — added the `__aarch64__` 64-bit/little-endian branch.

Also fixed in this app's JNI copy vs `media_demo/jni`: `stopListen` called the wrong VoE API (was `StartReceive`), and icu usage in `jni_helpers.cc` was replaced with hand-rolled UTF-16→UTF-8.

## Conventions

- New C/C++ files added to the CMake list need the standard WebRTC BSD license header (the parent tree's `PRESUBMIT.py` enforces it on commit).
- Java code follows the existing no-external-deps, no-AndroidX style; the app is one Activity.
- RTP dumps land in the app-scoped external dir (`getExternalFilesDir`); full native trace goes to logcat tag `WEBRTC`, not to a file.
