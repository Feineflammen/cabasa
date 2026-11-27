# Cabasa Android 0.1

Native Android source prototype using the approved v0.19 representative-ring DSP from the desktop project, with v0.17 calibration B (`calibration=.7`). No samples, network connection, microphone, or PC required at runtime. The five upstream DSP headers are unchanged. Android wrapper adds axis mapping, output gain (default 6x, adjustable 0–32x), a 20 ms gain fade and a safety output clamp. This is a source project, not a built APK.

## Build

- Android Studio, JDK 17, Android SDK platform 35, NDK 27.2.12479018 and CMake 3.22.1 (install using SDK Manager).
- Android Gradle plugin 8.9.0, Gradle 8.11.1. The ZIP does not include a Gradle wrapper binary. Use Android Studio with a local Gradle 8.11.1 distribution, or install Gradle 8.11.1 and run `gradle wrapper --gradle-version 8.11.1` in the project root, then `./gradlew assembleDebug` (Windows: `gradlew.bat assembleDebug`). Android Studio can also sync and run the app directly once Gradle is configured.
- Android 9+ (API 28), ARM64 or x86_64. Physical device with accelerometer recommended; gyroscope optional, but required for direct rotation control. USB debugging for installation from Android Studio. The output APK is `app/build/outputs/apk/debug/app-debug.apk` after a successful build.

## Play

Start in Live mode (120 simulated spheres, two representative rings; 8 kHz physics). Hold the phone securely and move it sideways or axially. Twist around the phone's long axis to rotate the virtual cylinder. Grip button temporarily increases the pressure to at least 80%. Strike button sends a virtual hit. The Studio mode (240 spheres) is experimental. Change mode while stopped. Begin with low media volume. Wired headphones or suitable speakers reproduce the instrument's high frequencies better than many phone speakers; Bluetooth may add substantial delay.

Sensors request 100 Hz, Android may deliver a different rate. Linear acceleration removes gravity; if unavailable, the accelerometer uses a simple low-pass gravity estimate. Phone X -> cabasa X, phone -Z -> cabasa Y, phone Y -> cabasa Z; gyro Y -> prescribed cylinder angular speed. Full rotating-frame inertial forces and sensor lever-arm correction are not implemented. The motion inputs are latest values per audio callback, with the existing DSP's 2 ms smoothing; no timestamped interpolation or recording. Stale readings expire after 100 ms. Grip is a simulated control, not actual pressure sensing. No background audio; stops on Activity pause. Audio route errors require manual restart.

AAudio float PCM callback, shared low-latency mode requested, actual output sample rate and 1 or 2 channels accepted. No allocation in callback. DSP allocated on heap before starting stream. Callback load is a single-block timing ratio, not whole-device CPU use. XRuns count is the platform-reported audio stream underrun/overrun counter (a negative value means unavailable/error). No mobile real-time or thermal guarantees. No new NEON implementation: upstream scalar path is used on ARM, subject to compiler auto-vectorization. The desktop performance result does not establish mobile performance. Keep the 600-bead offline reference separate.

## Tests and limitations

Host C++ smoke test: `c++ -std=c++17 -O3 -ffp-contract=off -Iapp/src/main/cpp tests/smoke.cpp -o smoke && ./smoke`. It verifies axis mapping, calibration B, finite stereo output including a hit, mono output and gain fade. See tests/results.txt. No Android SDK, NDK, Gradle or device was available in the development environment, so the JNI/AAudio bridge, Java UI, Gradle configuration and APK have not been built or run. No mobile timing, latency, battery or subjective sound tests. No audio examples bundled. A first device test should check XRuns, peak callback load, perceived response, volume and thermal behavior. Audio focus and seamless route recovery are not implemented in this prototype.

Official references: https://developer.android.com/ndk/guides/audio/aaudio/aaudio ; https://developer.android.com/develop/sensors-and-location/sensors/sensors_motion ; https://developer.android.com/build/releases/agp-8-9-0-release-notes
