#!/bin/sh
# Calligrus launcher for Termux. packaging/termux/build.sh installs it as $PREFIX/bin/calligrus (with the prefix filled
# in for @TERMUX_PREFIX@); the program itself is $PREFIX/libexec/calligrus/calligrus.
#
# Rendering goes to the device GPU when virglrenderer-android is installed: Mesa's virpipe driver talks to
# virgl_test_server_android, which this script starts when it is not running. Without it, Mesa's software renderer
# (llvmpipe) is used. A GALLIUM_DRIVER, MESA_LOADER_DRIVER_OVERRIDE or CALLIGRUS_SOFTWARE set by the user is respected
# and the driver is left alone; CALLIGRUS_SOFTWARE=1 is the way to ask for software rendering.
#
# CALLIGRUS_LAUNCHER tells the program which file starts it (for --register's menu entry).

PREFIX_DIR="@TERMUX_PREFIX@"
PROGRAM="$PREFIX_DIR/libexec/calligrus/calligrus"
LAUNCHER="$PREFIX_DIR/bin/calligrus"
VIRGL_SERVER=virgl_test_server_android
# The server listens on a socket under $TMPDIR (Termux: $PREFIX/tmp).
VIRGL_SOCKET="${TMPDIR:-$PREFIX_DIR/tmp}/.virgl_test"

# Is a virgl server running? Without pgrep, the socket's presence is the answer.
virgl_running() {
  if command -v pgrep >/dev/null 2>&1; then
    # The server's own command line (bare name or a path to it), not any shell that merely mentions it.
    pgrep -f "^([^ ]*/)?$VIRGL_SERVER( |\$)" >/dev/null 2>&1
  else
    [ -S "$VIRGL_SOCKET" ]
  fi
}

# Starts the virgl server detached and silenced, then waits up to about 2 s for its socket.
# Returns 0 when the socket is there (the server is ready), 1 otherwise.
start_virgl() {
  if ! virgl_running; then
    rm -f "$VIRGL_SOCKET"  # left behind by a server that has died
    nohup "$VIRGL_SERVER" >/dev/null 2>&1 &
  fi
  i=0
  while [ ! -S "$VIRGL_SOCKET" ] && [ "$i" -lt 20 ]; do
    sleep 0.1
    i=$((i + 1))
  done
  [ -S "$VIRGL_SOCKET" ]
}

if [ -n "${GALLIUM_DRIVER:-}" ] || [ -n "${MESA_LOADER_DRIVER_OVERRIDE:-}" ] || [ -n "${CALLIGRUS_SOFTWARE:-}" ]; then
  mode="as set by you"
elif command -v "$VIRGL_SERVER" >/dev/null 2>&1 && start_virgl; then
  export GALLIUM_DRIVER=virpipe
  mode="virgl"
else
  mode="software"
fi

if [ -n "${CALLIGRUS_TRACE:-}" ]; then
  echo "calligrus: rendering $mode" >&2
fi

export CALLIGRUS_LAUNCHER="$LAUNCHER"
exec "$PROGRAM" "$@"
