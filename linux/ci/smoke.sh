#!/bin/bash
# Starts ΨView on a virtual screen with one example after the other, uses it a little and takes pictures.
#
#   smoke.sh path/to/psiview OUTPUT_FOLDER
#
# Needs xvfb, openbox, picom, xdotool, imagemagick and dbus. Exit status 0 if every window came up, stayed up and reported no
# error, and every picture shows something. In OUTPUT_FOLDER: the pictures, results.txt, and the messages of what failed.
set -u
PSIVIEW="$1"
mkdir -p "$2"
OUT="$(cd "$2" && pwd)"
EXAMPLES="$(cd "$(dirname "$0")/../../examples" && pwd)"
WORK="$(mktemp -d)"
FAILED=0
note() { echo "$1" | tee -a "$OUT/results.txt"; }
fail() { FAILED=$((FAILED + 1)); note "FAILED $1"; }

export DISPLAY=:77 XDG_RUNTIME_DIR="$WORK/run" XDG_CONFIG_HOME="$WORK/config" XDG_DATA_HOME="$WORK/data" LIBGL_ALWAYS_SOFTWARE=1 GSK_RENDERER=gl GTK_A11Y=none
mkdir -p "$XDG_RUNTIME_DIR" "$XDG_CONFIG_HOME" "$XDG_DATA_HOME"
chmod 700 "$XDG_RUNTIME_DIR"
Xvfb :77 -screen 0 1320x860x24 +extension GLX > "$WORK/xvfb.log" 2>&1 &
SERVER=$!
trap 'kill $SERVER 2> /dev/null' EXIT
sleep 1
openbox > "$WORK/openbox.log" 2>&1 &
picom --backend xrender --config /dev/null > "$WORK/picom.log" 2>&1 &
sleep 0.5

APP=""
NAME=""
start() {   # NAME ARGUMENTS ...
    NAME="$1"
    shift
    dbus-run-session -- "$PSIVIEW" "$@" > "$WORK/$NAME.log" 2>&1 &
    APP=$!
    for _ in $(seq 40); do xdotool search --onlyvisible --class PsiView > /dev/null 2>&1 && break; sleep 0.25; done
    sleep "${WAIT:-3}"
}
look() {   # NAME: a picture of the screen, on which something is drawn
    import -window root "$OUT/$1.png"
    local colours
    colours=$(identify -format %k "$OUT/$1.png")
    if ! kill -0 "$APP" 2> /dev/null; then fail "$1: ΨView is not running any more"
    elif [ "$colours" -lt 2000 ]; then fail "$1: nothing is drawn ($colours colours)"
    else note "passed $1"; fi
}
stop() {
    xdotool key ctrl+q
    for _ in $(seq 20); do kill -0 "$APP" 2> /dev/null || break; sleep 0.25; done
    if kill -0 "$APP" 2> /dev/null; then fail "$NAME: ΨView did not quit"; kill "$APP"; fi
    wait "$APP" 2> /dev/null
    if grep -E "CRITICAL|psiview.*WARNING|terminate|Segmentation|Sanitizer" "$WORK/$NAME.log"; then
        cp "$WORK/$NAME.log" "$OUT/"
        fail "$NAME: messages, see $NAME.log"
    fi
}

start 01-welcome
look 01-welcome
stop
start 02-benzene "$EXAMPLES/benzene.out"
look 02-benzene
xdotool key ctrl+3
sleep 2
look 03-benzene-modes
xdotool key ctrl+1
sleep 1
xdotool key x
sleep 1
look 04-benzene-molecule
xdotool key ctrl+2 period period
sleep 2
look 05-benzene-other-orbital
xdotool key F9 shift+F9
sleep 1.5
look 06-benzene-without-panels
stop
start 07-water-slice "$EXAMPLES/water.out" --slice 1
look 07-water-slice
xdotool key ctrl+s
sleep 3
look 08-save-picture
xdotool key Escape
sleep 1
stop
WAIT=7 start 09-caffeine-potential-dark "$EXAMPLES/caffeine.out" --show potential --background dark
look 09-caffeine-potential-dark
stop
start 10-peroxide-scan "$EXAMPLES/hydrogen-peroxide-torsion.out" --show sequence
look 10-peroxide-scan
stop
printf 'no molecule in here\n' > "$WORK/bad.xyz"
start 11-unreadable-file "$WORK/bad.xyz"
look 11-unreadable-file
xdotool key Escape
sleep 1
stop

# pictures from the command line
for show in HOMO density potential; do
    if "$PSIVIEW" "$EXAMPLES/formaldehyde.out" --show "$show" --size 800x600 --picture "$OUT/picture-$show.png" > "$WORK/picture.log" 2>&1 &&
        [ "$(identify -format '%wx%h' "$OUT/picture-$show.png")" = 800x600 ]; then
        note "passed picture-$show"
    else
        fail "picture-$show: $(cat "$WORK/picture.log")"
    fi
done
note "$FAILED failed"
[ "$FAILED" = 0 ]
