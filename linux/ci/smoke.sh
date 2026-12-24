#!/bin/bash
# Starts ΨView on a virtual screen with one example after the other, uses it a little and takes pictures.
#
#   smoke.sh path/to/psiview OUTPUT_FOLDER
#
# Needs xvfb, openbox, picom, xdotool, imagemagick, poppler-utils, librsvg2-bin and dbus. Exit status 0 if every window came up, stayed up and reported no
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

SETTINGS="$XDG_CONFIG_HOME/psiview/settings.ini"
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
rm "$SETTINGS"   # which hides the panels now
start 07-water-slice "$EXAMPLES/water.out" --slice 1
look 07-water-slice
xdotool key ctrl+s
sleep 3
look 08-save-picture
xdotool key Escape
sleep 1
# a point typed into the isovalue is not the key for the next orbital: HOMO stays chosen in the list
homo() { import -window root "$WORK/list.png" && convert "$WORK/list.png" -crop 40x12+185+577 +repage -format '%[fx:int(255*mean.r)]' info:; }   # the red of its row: less if it is chosen
xdotool mousemove 1195 154 click --repeat 3 --delay 60 1
sleep 1
before=$(homo)
xdotool type --delay 80 "0.05"
sleep 1.5
typed=$(homo)
xdotool key Return
sleep 0.5
xdotool key period
sleep 1.5
moved=$(homo)
if [ "$typed" -gt $((before + 12)) ]; then fail "isovalue: typing a number has changed the orbital ($before, $typed)"
elif [ "$moved" -le $((before + 12)) ]; then fail "isovalue: the key for the next orbital does nothing ($before, $moved)"
else note "passed isovalue ($before, $typed, $moved)"; fi
stop
# options are for one run: the settings of the user stay
mkdir -p "$(dirname "$SETTINGS")"
printf '[style]\nrepresentation=2\npalette=3\n[window]\nappearance=1\n' > "$SETTINGS"
start settings "$EXAMPLES/water.out" --labels numbers --background dark
xdotool key F9
sleep 1.5
stop
if grep -qx "representation=2" "$SETTINGS" && grep -qx "palette=3" "$SETTINGS" && grep -qx "labels=0" "$SETTINGS" && grep -qx "appearance=1" "$SETTINGS" && grep -qx "side-panel=0" "$SETTINGS"; then
    note "passed settings"
else
    fail "settings: $(tr '\n' ' ' < "$SETTINGS")"
fi
rm "$SETTINGS"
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

# pictures from the command line: the graphics card, the light followed, and PDF and SVG files, drawn by other programs
make() {   # NAME.ENDING ARGUMENTS ...
    local file="$OUT/$1"
    shift
    if ! "$PSIVIEW" "$EXAMPLES/formaldehyde.out" --show HOMO --size 800x600 --transparent "$@" --picture "$file" > "$WORK/picture.log" 2>&1 || [ ! -s "$file" ]; then
        fail "$(basename "$file"): $(cat "$WORK/picture.log")"
        return 1
    fi
}
like() {   # NAME PICTURE: not far from the one the light made
    local d
    convert "$OUT/ray.png" -background white -flatten "$WORK/a.png"
    convert "$2" -background white -flatten -resize '800x600!' "$WORK/b.png"
    d="$(compare -metric MAE "$WORK/a.png" "$WORK/b.png" null: 2>&1 | sed 's/.*(\(.*\))/\1/')"
    if awk -v d="$d" 'BEGIN { exit !(d ~ /^[0-9.e-]+$/ && d + 0 < 0.02) }'; then note "passed $1 ($d)"; else fail "$1: differs by $d"; fi
}
make ray.png --ray
alpha="$(convert "$OUT/ray.png" -format '%[fx:p{2,2}.a] %[fx:p{400,300}.a]' info:)"
[ "$alpha" = "0 1" ] && note "passed ray.png" || fail "ray.png: opacity in the corner and in the middle $alpha"
make card.png && like card.png "$OUT/card.png"
if make drawing.svg; then
    rsvg-convert -w 800 "$OUT/drawing.svg" -o "$OUT/drawing-svg.png" && like drawing.svg "$OUT/drawing-svg.png"
    ! grep -q "<image" "$OUT/drawing.svg" || fail "drawing.svg: has pixels in it"
fi
if make drawing.pdf --labels numbers --width 8.4; then
    pdftoppm -r 242 -singlefile -png "$OUT/drawing.pdf" "$OUT/drawing-pdf" && make drawing-labels.svg --labels numbers && rsvg-convert -w 800 "$OUT/drawing-labels.svg" -o "$OUT/drawing-labels.png"
    pdffonts "$OUT/drawing.pdf" | grep -q "CID TrueType .* yes yes yes" || fail "drawing.pdf: its font is not in it"
    [ "$(pdftotext "$OUT/drawing.pdf" - | tr -d '[:space:]' | grep -o '[CHO]' | sort | tr -d '\n')" = "CHHO" ] || fail "drawing.pdf: its letters are not text"
    note "passed drawing.pdf"
fi
make traced.pdf --ray && pdftoppm -r 116.8 -singlefile -png "$OUT/traced.pdf" "$OUT/traced-pdf" && like traced.pdf "$OUT/traced-pdf.png"
make traced.svg --ray && rsvg-convert -w 800 "$OUT/traced.svg" -o "$OUT/traced-svg.png" && like traced.svg "$OUT/traced-svg.png"
"$PSIVIEW" "$EXAMPLES/water.out" --picture /nowhere/water.svg > "$WORK/picture.log" 2>&1 && fail "a file that cannot be written is not reported"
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
