# Building Calligrus

Calligrus is C++20 with CMake. CMake downloads and builds the dependencies itself (Dear ImGui, GLFW, md4c, stb,
libwebp, toml++, zlib, HarfBuzz, FreeType): `cmake/deps.cmake` pins each one to a release tarball with a SHA-256, and
they are linked in statically. Fonts, themes, the demo document and the syntax grammars are compiled into the
executable, so the result is a single file. Release builds also drop unused code and data at link time (`/OPT:REF /OPT:ICF` on MSVC, `--gc-sections` on GCC and Clang). The first configure needs network access; the downloaded archives are kept
in `<build folder>/_downloads` (set the environment variable or CMake variable `CALLIGRUS_DOWNLOAD_DIR` to share them
between build folders; CI caches that folder).

The environment variable `CALLIGRUS_COMPILER_LAUNCHER` (opt-in, for example `sccache`) wraps the C/C++ compiler in the Windows, Linux and Android builds; CI sets it. Unset, the build is unchanged.

A plain build needs nothing but CMake and a compiler:

```sh
cmake -S . -B build && cmake --build build --config Release
```

To build against the system's libraries instead (experimental: not tested in CI; for distribution packagers), configure with
`-DCALLIGRUS_USE_SYSTEM_LIBS=ON`. CMake then needs pkg-config and the development packages of md4c, libwebp, toml++,
HarfBuzz (with the subsetter), GLFW 3, zlib, FreeType and stb. Dear ImGui is still downloaded, because it is built with
options (FreeType, 32-bit characters) that distributions do not ship.

## Windows

Needs Visual Studio 2022 (or the Build Tools) with the C++ workload, and CMake.

```powershell
.\build.ps1                      # Release build in build\ ; output build\Release\calligrus.exe
.\build.ps1 -Config Debug        # or: -BuildDir build-debug
```

Every library and the C/C++ runtime (`/MT`) are linked in, so `calligrus.exe` needs no DLLs.

## Linux

Needs a C/C++ compiler, CMake, Ninja (or make) and the X11 / Wayland / OpenGL development packages GLFW builds
against. On Ubuntu:

```sh
sudo apt install build-essential cmake ninja-build pkg-config \
    libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libgl-dev \
    libxkbcommon-dev libwayland-dev wayland-protocols libxext-dev
./build.sh                       # Release build in build/ ; output build/calligrus
./build.sh Release --test        # also runs every build/calligrus-*-test
```

The release packages (x86-64 and ARM64) are built by CI inside `manylinux_2_28` containers (AlmaLinux 8, glibc 2.28, `gcc-toolset-14`) so that they run on older distributions (glibc 2.28 or newer: Debian 10+, Ubuntu 20.04+, RHEL 8+). The executable links the C++ runtime statically (`-static-libstdc++ -static-libgcc`) and does not link OpenGL at all: GLFW opens X11, Wayland and EGL when the window is created, and Calligrus's own GL calls (`src/gl_funcs.h`) are looked up with `glfwGetProcAddress` right after the context is made current. `scripts/check-portable.sh build/calligrus 2.28` checks the result (only `libc` and `libm` as needed libraries, no `GLIBC_` symbol above 2.28, no `GLIBCXX_`/`CXXABI_`); CI runs it after each Linux build. On a newer system the check reports the higher glibc version, which is expected: pass the version your machine has as the second argument to see the rest.

`BUILD_DIR=/some/other/dir ./build.sh` builds outside the source tree; `CALLIGRUS_USE_SYSTEM_LIBS=ON ./build.sh` uses
the distribution's libraries (experimental: not tested in CI).

Installing (optional): `cmake --install build --component calligrus --prefix /usr/local` (or `sudo cmake --install build --component calligrus` for the default prefix) puts `calligrus` in `bin/`, the desktop entry in `share/applications/` and the icons in `share/icons/hicolor/`, so application launchers list it. Only the program and those three files are installed (the `calligrus` component: the libraries the build fetched have install rules of their own, left out here), not the tests or tools. Without an install, `calligrus --register` adds the same entry for your user (see the README).

## Termux (Android, as a desktop app)

Inside [Termux](https://termux.dev) Calligrus builds and runs like the Linux desktop app (GLFW over X11, `src/platform_linux.cpp`, OpenGL loaded at run time), shown by Termux:X11. This is not the APK: CMake tells them apart. The APK build (Gradle, the NDK toolchain) passes `-DCALLIGRUS_ANDROID_APP=ON` (or has `ANDROID_ABI`), and the C++ sources then see the macro `CALLIGRUS_ANDROID_APP`; the sources never test `__ANDROID__`, because Termux's clang defines that too. A CMake run inside Termux reports `CMAKE_SYSTEM_NAME` Android without an NDK toolchain, which sets `CALLIGRUS_TERMUX`: the desktop build, without the glibc-only flags (`-static-libstdc++`, `scripts/check-portable.sh`).

```sh
pkg install clang cmake ninja pkg-config git libx11 libxrandr libxinerama libxcursor libxi xorgproto mesa mesa-dev libglvnd-dev termux-x11-nightly virglrenderer-android
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build   # or: bash build.sh
termux-x11 :1 &                                                          # then, in the X server's session:
DISPLAY=:1 build/calligrus README.md
```

In the installed package, `$PREFIX/bin/calligrus` is a launcher script (`packaging/termux/calligrus-wrapper.sh`) and the program is `$PREFIX/libexec/calligrus/calligrus`. The launcher starts `virgl_test_server_android` when `virglrenderer-android` is installed and sets `GALLIUM_DRIVER=virpipe`, so OpenGL goes to the device GPU; `GALLIUM_DRIVER`, `MESA_LOADER_DRIVER_OVERRIDE` or `CALLIGRUS_SOFTWARE=1` set by you are respected, and `CALLIGRUS_SOFTWARE=1` gives software rendering. It also exports `CALLIGRUS_LAUNCHER`, so `calligrus --register` writes the launcher into the menu entry.

The release `.deb` is built by CI (the `termux` job) with Termux's official package builder (`ghcr.io/termux/package-builder`, run through termux-packages' `scripts/run-docker.sh`) from the recipe `packaging/termux/build.sh`: it cross-compiles for aarch64 with the NDK and the Termux sysroot, build only (no tests run there). To build it yourself on an x86-64 Linux machine with Docker: clone termux-packages, copy `packaging/termux/build.sh` to its `packages/calligrus/build.sh` and a copy of this source tree (without `build*` and `.git`) to its `calligrus-src/`, then `./scripts/run-docker.sh ./build-package.sh -a aarch64 calligrus`; the package lands in its `output/`.

## Android

Calligrus also runs on Android (a spike: see spec section 35). The app is the same C++ as the desktop app, loaded by
GameActivity; its Java side is in `android/` (a Gradle project). Several documents are open in tabs behind a toolbar button, and the tabs are restored after the process is killed (spec section 35; to try it on an emulator, open several files with `adb shell am start -a android.intent.action.VIEW -d content://... -t text/markdown`, or through the picker, then `adb shell am force-stop io.github.thekaossphere.calligrus` and start the app again). Needs a Linux machine (or WSL) with:

- the Android SDK (platform 36, build-tools 35 or 36, CMake 3.22.1) and NDK 27.2.12479018 (`ANDROID_HOME`; the NDK is
  found as `$ANDROID_HOME/ndk/27.2.12479018`), and JDK 17 for Gradle;
- network access for the first build: Gradle's CMake downloads and builds the libraries for each CPU with the NDK
  toolchain, exactly as on the desktop (`cmake/deps.cmake`). Set `CALLIGRUS_DOWNLOAD_DIR` to keep the archives outside
  the build folders.

```sh
export ANDROID_HOME=~/Android/Sdk ANDROID_NDK_HOME=~/Android/Sdk/ndk/27.2.12479018
export JAVA_HOME=/usr/lib/jvm/java-17-openjdk-amd64
cd android
sh gradlew assembleDebug                          # app/build/outputs/apk/debug/app-debug.apk (arm64-v8a + x86_64)
sh gradlew assembleDebug -PcalligrusAbis=x86_64   # one CPU only (faster)
adb install -r app/build/outputs/apk/debug/app-debug.apk
```

The first build compiles the libraries (a few minutes per CPU); later ones reuse them. Run in the emulator
headless with `emulator -avd NAME -no-window -no-audio -gpu swiftshader_indirect` (KVM makes it usable).

### Android release build

`assembleRelease` needs no credentials and gives an unsigned, optimised APK (native Release, symbols stripped, R8 on;
arm64-v8a only unless `-PcalligrusAbis=arm64-v8a,x86_64`). `versionName` is read from `project(calligrus VERSION ...)`
in `CMakeLists.txt`; `versionCode` is in `android/app/build.gradle.kts`.

```sh
cd android
sh gradlew assembleRelease     # app/build/outputs/apk/release/app-release-unsigned.apk
```

An unsigned APK does not install. Sign it on the machine that holds your keystore (Windows, PowerShell; needs the
Android SDK build-tools, found through `ANDROID_HOME` / `ANDROID_SDK_ROOT` / `C:\tools\android-sdk`):

```powershell
.\android\sign-release.ps1 -Apk calligrus-0.1.0-unsigned.apk
# -Out (default: <name>-signed.apk), -Keystore (default %USERPROFILE%\.kaoss\kaoss-release.jks), -Alias (default calligrus)
```

The script runs `zipalign` and `apksigner`; apksigner asks for the password itself and the script then prints the
certificate. Keep the keystore out of the repository.

For CI, Gradle signs the release itself when all of these environment variables are set (nothing is read from files in
the tree): `CALLIGRUS_RELEASE_KEYSTORE` (path), `CALLIGRUS_RELEASE_STORE_PASSWORD`, optionally
`CALLIGRUS_RELEASE_KEY_ALIAS` (default `calligrus`) and `CALLIGRUS_RELEASE_KEY_PASSWORD` (default: the store password).
Otherwise the APK stays unsigned.

GitHub Actions does this with two repository secrets: `CALLIGRUS_KEYSTORE_B64` (the keystore, base64) and
`CALLIGRUS_KEYSTORE_PASSWORD` (store and key password; the alias is `calligrus`). The CI `android` job builds a signed
APK when they exist (artifact `calligrus-android`) and an unsigned one otherwise (fork pull requests). The release workflow reuses the signed APK of the tagged commit's CI run (it builds the APK itself when there is no such run), and attaches `calligrus-<tag>-android-arm64.apk` to the draft release.

## Tests

Every `calligrus-*-test` executable in the build folder is a console test with exit code 0 on success (no window).

The visual suite renders about 130 screenshots headless and compares them with `spec/tests/visual/refs/<os>/`:

```sh
cd spec/tests/visual
python run.py                    # needs Python 3 with Pillow; PyMuPDF is optional (PDF text checks)
python run.py --update           # accept the current output as the new references
```

On Linux it runs under `xvfb-run` (install `xvfb`), with `DISPLAY` and `WAYLAND_DISPLAY` removed so no window opens.
`scripts/check-linux.sh` builds, runs every test and the visual suite in one go. See `spec/tests/visual/README.md`.

### Old graphics drivers

Calligrus asks for OpenGL 3.3 core and falls back to 3.0, 2.1 and OpenGL ES 2.0 (spec section 36); every picture, formula, diagram and glyph page also fits the GPU's texture limit. To test that on a machine with a modern GPU, set these environment variables (read once at start-up) before `python run.py` or a normal run:

- `CALLIGRUS_GL=3.3|3.0|2.1|es2` forces one context level; the program exits with a message if that level cannot be created (ES 2.0 may not exist on a Windows desktop driver). With `CALLIGRUS_TRACE=1` the level reached is printed. On Linux, `MESA_GL_VERSION_OVERRIDE=2.1 MESA_GLSL_VERSION_OVERRIDE=120` makes Mesa itself act as a 2.1-only driver.
- `CALLIGRUS_MAX_TEXTURE=2048` pretends the GPU's texture limit is 2048 (a Raspberry Pi 3B); the smallest value is 256. Larger diagrams and pictures then come out a little softer, so a few screenshots may differ.
- `CALLIGRUS_GL_NO_FBO=1` makes script mode draw into the hidden window instead of a framebuffer object, as it does when the driver has none; the PDF exports of the visual suite then stop (their pages are taller than a screen), the screenshots do not.

## Editor plugins

`editors/emacs/calligrus.el` and `editors/nvim` drive `calligrus --editor` (live preview, cursor sync, Ctrl+click back
to the source). See the README in each folder; the Emacs tests run with
`emacs --batch -l editors/emacs/test/calligrus-test.el -f ert-run-tests-batch-and-exit`.
