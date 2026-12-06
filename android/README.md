# Percussion Android 0.15 – cabasa, egg shaker, rain stick

Three playable shakers for Android phones: cabasa, egg shaker and rain stick. No samples, no network: the sound is computed live from the phone's motion sensors.

## Instruments

| | play by | hand on the pad | engine |
|---|---|---|---|
| Cabasa | twisting the phone around its long axis | holds the bead chain: full scrape | `dsp/CabasaLite.h` |
| Shaker-Ei (egg) | shaking | cups the egg: quieter, darker | `dsp/EggShaker.h` |
| Regenmacher (rain stick) | tilting / turning the phone over | damps the tube | `dsp/RainStick.h` |

**Egg shaker:** four clouds of fine granulate inside a 38 x 26 mm ellipsoidal shell, moved by acceleration and gravity. Impacts on the shell give very dense bursts (thousands of tiny grain hits, ~12 ms spread), grains pressed against the wall roll, loose grains rattle softly; impact loudness grows with (speed − 0.25 m/s)^1.5 so gentle motions stay soft (−9 dB at a third of the shake strength), slow tilting is silent. Bright, thin plastic shell (centroid ~9.5 kHz, 5 % of the energy below 4 kHz). At rest the grains lie at the bottom: silent. (0.8 used fewer, heavier "balls" and a 2.6 kHz shell mode and sounded like a drum with balls in it.)

**Rain stick:** ~120 seeds in 64 parcels along a 90 cm tube with pins. When the tube is turned over, the parcels slip out of the pile one after another (every ~70 ms) and fall through the pins at ~20 cm/s (each parcel 0.6–1.4x): the rain swells over 3–4 s, trickles and runs out after about 8–10 s, with at most ~1500–2000 seed hits per second. Each hit is a short rounded tick of a seed on a wooden pin (resonances at 3.1 and 5.3 kHz, centroid ~4.2 kHz), so single seeds stay audible as drops. History: 0.8 (4500 hits/s, sharp) crackled like a Geiger counter in a contaminated basement, 0.9 (~20000 hits/s) rushed like a monsoon, 0.10 (~5000 hits/s) was still too dense. Landing and shaking patter softly.

**Pictures:** the instrument pictures (`app/src/main/res/drawable-nodpi/instrument_*.webp`, generated images supplied by the project owner) are shown on the selector buttons and in the play pad: clearly while stopped, dimmed behind the curves while playing. Backgrounds were removed with `tools/cutout.py` (border-connected light, low-saturation pixels become transparent, shadows stay as a faint dark shade; `python3 tools/cutout.py in.png out.webp 640 [tinted-shadow-saturation]`). The launcher icon is the project owner's generated artwork (egg with cabasa chain and dot pattern) as an adaptive icon (`res/mipmap-anydpi-v26/ic_launcher.xml`): the artwork inside its neon frame fills the 72 dp viewport, so every launcher shape (circle, squircle, ...) shows the whole egg; a rounded-square PNG of the full artwork is the fallback.

Both are tuned by plausibility, not against reference recordings. Switching instruments fades over 15 ms. The phone's attitude comes from Android's gravity sensor (or a low-passed accelerometer).



**Download (release APK, built by CI):** https://github.com/Feineflammen/cabasa/releases/latest/download/Shaker.apk

The **Info** button shows the version and links to [feineflammen.de](https://feineflammen.de).

## Playing the cabasa – like holding a real one

- **One hand** holds the phone upright like the handle and twists it back and forth around its long axis.
- **The other hand** rests its fingers on the large pad: that is the hand on the bead chain. The chain is held while the cylinder turns underneath it, which gives the full scraping sound. Without fingers on the pad the loose chain mostly turns along and only rustles softly.
- More fingers / more skin on the pad = firmer grip: shorter, darker, louder scrape. **Griffkraft** scales the grip.
- **Anschlag** hits the chain. Shaking makes the chain rattle; accelerations below 3 m/s² are ignored (twisting leaks a few m/s² of gravity into Android's linear acceleration, which made a loose chain clack). Fingers may slip for up to 150 ms without releasing the chain.
- The pad draws live curves of the last 4 s: twist and raw sensor jolt (upper band, dead-zone line at 3 m/s²), scrape activity, clack (slap) activity and output peak (lower band). The bottom line shows live twist rate, grip, strongest jolt, CPU load and underruns.
- Headphones reproduce the high frequencies much better than most phone speakers. Start with a low media volume.

## Why a new engine

Version 0.1 ran a rigid-body simulation of 120–240 individual beads at 8 kHz in the audio callback. On a real phone this cost 50–280 % of the available time per audio block, so the sound broke up exactly while playing. Version 0.2 replaces it with `CabasaLite` (`app/src/main/cpp/dsp/CabasaLite.h`):

- 10 chain rings with radial and axial play are moved by the phone's acceleration and the hand pressure, hit the cylinder or end caps, and scrape along 72 ridges when the cylinder is twisted. Mechanics run per audio sample (no fixed physics grid, no comb artefacts).
- Every contact produces a stream of very short clicks (velvet noise) whose density follows the contact activity, shaped by a metallic high-frequency filter and three short shell resonances.
- When nothing moves and all sounds have decayed, the engine idles and outputs exact silence.

Measured offline at 48 kHz (`tests/render_demo.cpp phone`: wrist twist ±6 rad/s at 2.2 Hz with fingers on the pad), compared with a real cabasa recording (Duke Sonic Dictionary, "Cabasa Playing"):

| | real cabasa | CabasaLite |
|---|---|---|
| spectral centroid | 11.0 kHz | 11.0 kHz |
| energy 8–16 kHz | 75 % | 68 % |
| crest factor (10 ms) | 10.9 dB | 10.6 dB |
| left/right correlation | 0.29 | 0.29 |
| CPU load (host, one core) | – | 2–7 % playing, ~0 % at rest |

Twisting dominates the sound: a held chain is about 8 dB louder than a loose one, three times the twist speed is about 12 dB louder, shaking stays in the background. The ridge ripple is kept weak because the 60 beads of a ring cross the ridges at staggered times; a strong ripple sounded like a ratchet.

The reference values of the real recording come from an earlier analysis; motion, microphone and room differ, so this is a plausibility check, not proof of acoustic equivalence. Parameters are effective values, not measurements of a specific instrument.

## Audio and sensors

AAudio float stream, low-latency shared mode; the buffer grows by one burst after each underrun (max 40 ms). Denormals are flushed to zero in the callback, output passes a soft limiter (linear up to 0.5, never above 0.95). Sensors are requested at 200 Hz (HIGH_SAMPLING_RATE_SENSORS), falling back to 100 Hz and the game rate if a phone refuses; they are smoothed over 8 ms. While the phone is twisted, accelerations are attenuated (factor 1/(1+(ω/4)²)), because twisting jolts the phone by up to ~10 m/s² and a twisted cabasa scrapes rather than clacks. Phone X → cylinder X, phone −Z → cylinder Y, phone Y → cylinder axis, gyroscope Y → twist.

The screen shows sample rate, callback load (last and maximum), underruns ("Aussetzer"), buffer and output level.

## Build and test

- CI (`.github/workflows/android.yml`) runs the host smoke test on every push; on `main` it then builds the signed release APK and publishes it as a GitHub release (see [Signing](#signing)).
- Local: Android Studio with JDK 17, SDK 35, NDK 27.2.12479018, CMake 3.22.1, Gradle 8.11.1.
- Host smoke test: `c++ -std=c++17 -O2 -Iapp/src/main/cpp tests/smoke.cpp -o smoke && ./smoke`
- Listening renders: `c++ -std=c++17 -O2 -Iapp/src/main/cpp tests/render_demo.cpp -o render_demo && ./render_demo twist twist.wav`

The debug APK is signed with a fixed, public debug key (`app/debug.keystore`, standard Android debug credentials) so new builds install over old ones. It is not a release key.

## Signing

Release APKs are built on every push to `main` and published under [Releases](../../../releases). They are signed with a fixed release key, so new builds install as updates over older ones. The key is not part of this repository; the workflow reads it from two repository secrets:

- `ANDROID_KEYSTORE_BASE64` – the keystore file, base64-encoded
- `ANDROID_KEYSTORE_PASSWORD` – its password (key alias `shaker`)

Certificate SHA-256: `C7:B5:43:65:48:9D:17:CE:E7:E2:1D:7D:CF:03:CA:6D:93:16:6A:9E:30:72:1C:99:C2:BB:6D:9D:8D:B2:E9:5F`. The workflow fails if an APK is signed with any other key.

`app/debug.keystore` holds the public standard Android debug key. It only signs local test builds; versions up to 0.14 (the old debug APKs from the `android-ci` branch) were signed with it. Moving from one of those to a release build needs one uninstall.
