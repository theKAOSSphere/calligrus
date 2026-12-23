# Termux package recipe for Calligrus (termux-packages format: this file becomes packages/calligrus/build.sh).
#
# CI (.github/workflows/ci.yml, job "termux") clones termux-packages, copies this file to packages/calligrus/build.sh and a
# copy of this repository (without .git and build folders) to calligrus-src/ next to it, then runs Termux's package builder:
#   ./scripts/run-docker.sh ./build-package.sh -a aarch64 calligrus
# (ghcr.io/termux/package-builder; the checkout is mounted at /home/builder/termux-packages). The package lands in output/.
#
# The program is the desktop app (GLFW over X11, shown by Termux:X11), not the APK: the CMake run is Termux's own
# (CMAKE_SYSTEM_NAME Android, no NDK toolchain file), which CMakeLists.txt calls CALLIGRUS_TERMUX. The libraries it needs
# (FreeType, HarfBuzz, zlib, libwebp, GLFW, ...) are downloaded and built by CMake itself (FetchContent), as everywhere.

TERMUX_PKG_HOMEPAGE=https://github.com/theKAOSSphere/calligrus
TERMUX_PKG_DESCRIPTION="Native Markdown and Org viewer with its own TeX engine (desktop app for Termux:X11)"
TERMUX_PKG_LICENSE="GPL-3.0"
TERMUX_PKG_MAINTAINER="@termux"
# Version: the project() line of CMakeLists.txt, the one place it lives.
TERMUX_PKG_VERSION=$(sed -n 's/^project(calligrus VERSION \([0-9][0-9.]*\).*/\1/p' "$TERMUX_SCRIPTDIR/calligrus-src/CMakeLists.txt" | head -n 1)
TERMUX_PKG_AUTO_UPDATE=false
TERMUX_PKG_SKIP_SRC_EXTRACT=true
# GLFW opens the X11 libraries when the window is created and the GL library when the context is made, so they are
# run-time dependencies (Mesa gives llvmpipe, the software renderer, and libEGL for the OpenGL ES fallback).
TERMUX_PKG_DEPENDS="libandroid-spawn, libc++, libglvnd, libx11, libxcursor, libxi, libxinerama, libxrandr, mesa"
# virglrenderer-android gives the GPU (through Mesa's virpipe driver); the wrapper uses it when it is there, else software.
TERMUX_PKG_RECOMMENDS="virglrenderer-android"
TERMUX_PKG_BUILD_DEPENDS="libglvnd-dev, mesa-dev, libxext, libxrender, xorgproto"
TERMUX_PKG_EXTRA_CONFIGURE_ARGS="-DCALLIGRUS_ANDROID_APP=OFF -DCMAKE_BUILD_TYPE=Release"

# The downloaded libraries go into the package's own build folder, which the builder always owns (a folder shared
# with the CI host was not writable for the builder's user). CMake reads CALLIGRUS_DOWNLOAD_DIR.
termux_step_pre_configure() {
	export CALLIGRUS_DOWNLOAD_DIR="$TERMUX_PKG_BUILDDIR/_downloads"
	mkdir -p "$CALLIGRUS_DOWNLOAD_DIR"
	# posix_spawn only exists from Android 9 (API 28); Termux packages target older APIs and get it from libandroid-spawn.
	LDFLAGS+=" -landroid-spawn"
}

# The source is the checkout CI put next to this recipe, not a download.
termux_step_get_source() {
	mkdir -p "$TERMUX_PKG_SRCDIR"
	cp -a "$TERMUX_SCRIPTDIR/calligrus-src/." "$TERMUX_PKG_SRCDIR/"
}

# Only the programs, calligrus and calligrus-tex (the console tests cannot run here, and would only add build time).
termux_step_make() {
	cmake --build . --target calligrus calligrus-tex -j "$TERMUX_PKG_MAKE_PROCESSES"
}

# The program, its desktop entry, the icons and the editor plugins (the "calligrus" install component, see CMakeLists.txt).
# The program goes to libexec; bin/calligrus is the launcher (packaging/termux/calligrus-wrapper.sh), which starts the
# virgl server when virglrenderer-android is installed and then runs the program with CALLIGRUS_LAUNCHER set.
# bin/calligrus-tex (the TeX renderer, see CMakeLists.txt) is installed as is: it needs no launcher and nothing here moves it.
termux_step_make_install() {
	cmake --install . --component calligrus
	local root="${DESTDIR:-}"
	mkdir -p "$root$TERMUX_PREFIX/libexec/calligrus"
	mv "$root$TERMUX_PREFIX/bin/calligrus" "$root$TERMUX_PREFIX/libexec/calligrus/calligrus"
	sed "s|@TERMUX_PREFIX@|$TERMUX_PREFIX|g" "$TERMUX_PKG_SRCDIR/packaging/termux/calligrus-wrapper.sh" > "$root$TERMUX_PREFIX/bin/calligrus"
	chmod 755 "$root$TERMUX_PREFIX/bin/calligrus"
}
