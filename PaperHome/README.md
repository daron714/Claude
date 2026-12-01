# Paper Home

A minimal, e-ink–native Android launcher for the **Boox Go Color 7 Gen II**
(Android 13). Flat ink-on-paper, serif clock, text-first app list — designed to
look calm and considered on a Kaleido 3 panel instead of fighting it with
blur, gradients, and animation the screen can't render.

This is a **real, buildable Android app**, not a mockup. No root required.

---

## What it does (v1)

- Serif clock + date header
- A scrollable, alphabetical list of all your installed apps (tap to launch)
- A dock of favorite apps (edit the list in code)
- No ripple/animation (those ghost on e-ink), no shadows, one muted accent

## What it deliberately does NOT do yet

Search, folders, gestures, widgets, settings UI, reading-progress card. Those are
v2 — live with v1 for a week first and let the real annoyances define the backlog.

---

## Prerequisites

1. A computer (Mac / Windows / Linux). **You cannot build an APK on the Boox itself.**
2. [Android Studio](https://developer.android.com/studio) (free). It bundles the
   JDK 17 and Android SDK you need.

## Build it

1. Open **Android Studio** → **Open** → select this `PaperHome` folder.
2. Let it sync. On first open it will **download the Gradle wrapper and SDK bits
   automatically** and may prompt to install any missing SDK components — accept.
3. Build the APK: **Build → Build App Bundle(s) / APK(s) → Build APK(s)**.
4. When it finishes, click **locate** in the popup. The file is at:
   `app/build/outputs/apk/debug/app-debug.apk`

> Command-line alternative (after Android Studio has generated the wrapper, or if
> you have Gradle installed): `./gradlew assembleDebug`

## Install it on the Boox

**Option A — sideload (no computer needed after build):**
1. Copy `app-debug.apk` to the Boox (USB, cloud drive, or email to yourself).
2. On the Boox, open the file → **Install**. Approve "install unknown apps" if asked.

**Option B — ADB over USB:**
```
adb install app/build/outputs/apk/debug/app-debug.apk
```

## Activate it

1. On the Boox: **Settings → Apps → Default apps → Home app → Paper Home.**
2. **Whitelist it from Boox auto-freeze** (App Optimization settings) so the system
   doesn't hibernate your launcher.
3. Optional: set Paper Home's refresh mode to **Fast** in Boox's per-app settings.

To revert at any time: **Settings → Apps → Default apps → Home app → Boox Launcher.**
Fully reversible.

---

## Customize

- **Dock favorites:** edit `FAVORITE_PACKAGES` at the top of
  `app/src/main/java/com/paperhome/launcher/ui/HomeScreen.kt`. Use real package
  names (e.g. `org.koreader.launcher`). Missing ones are skipped silently.
- **Colors / type:** `app/src/main/java/com/paperhome/launcher/ui/Theme.kt`.
- **Layout:** `HomeScreen.kt`.

## Notes / honesty

- This project was scaffolded to be correct and build in Android Studio, but it has
  **not been compiled in this session** (no Android SDK here). If the first sync
  flags a version mismatch, Android Studio will offer a one-click fix — take it.
- Package visibility on Android 11+ requires the `<queries>` block in
  `AndroidManifest.xml`; it's already there. Remove it and your app list goes empty.
