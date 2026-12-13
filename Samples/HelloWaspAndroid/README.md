# HelloWaspAndroid

The Android host sample: a NativeActivity app (no Java code) that shows the demo
scene (`Samples/Common`) with the TheForge Vulkan backend. Its native library is
`native/main.c`; Gradle builds the whole Wasp tree through CMake.

Needs Gradle 8.9+ (no wrapper is checked in), JDK 17, and from the Android SDK:
platform 35, NDK `27.0.12077973`, CMake `3.31.6`.

```sh
cd Samples/HelloWaspAndroid
gradle assembleDebug
adb install -r app/build/outputs/apk/debug/app-debug.apk
adb shell am start -n org.wasp.hellowasp/android.app.NativeActivity            # until closed
adb shell am start -n org.wasp.hellowasp/android.app.NativeActivity --ei frames 120
adb logcat -s HelloWasp Wasp                                                      # output
```

- TheForge renders on Android for **arm64-v8a only**. The x86_64 emulator images
  of API 30+ run arm64 apps through binary translation, which is how CI starts it.
  Hosted emulators only have software Vulkan (SwiftShader), which TheForge does not
  use, so there the app logs "no supported GPU" and exits; it renders on devices.
- The demo content is packaged as assets and copied to internal storage on start
  (the engine reads content through the file system). Script plugins are found in
  the app's native library folder (`useLegacyPackaging`, so they are extracted).
