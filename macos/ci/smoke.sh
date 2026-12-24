#!/bin/bash
# Starts the built ΨView.app with one example after the other, compares the texts in its window with what they should be and
# takes pictures of the screen.
#
#   smoke.sh path/to/ΨView.app OUTPUT_FOLDER
#
# Exit status 0 if everything was found. In OUTPUT_FOLDER: a picture and the texts of every step, crash reports, results.txt.
set -u
APP="$1"
OUT="$2"
HERE="$(cd "$(dirname "$0")" && pwd)"
mkdir -p "$OUT"
WORK="$(mktemp -d)"
FAILED=0
note() { echo "$1" | tee -a "$OUT/results.txt"; }
fail() { FAILED=$((FAILED + 1)); note "FAILED $1"; echo "::error::smoke test: $1"; }

UI="$WORK/uitool"
swiftc -O -o "$UI" "$HERE/uitool.swift" || exit 2
"$UI" mode 1440 900
sleep 2

quit() {
    osascript -e 'tell application id "org.psilab.PsiView" to quit' > /dev/null 2>&1
    for _ in $(seq 20); do pgrep -x "ΨView" > /dev/null || return 0; sleep 0.25; done
    pkill -x "ΨView"
    sleep 0.5
}

# picture NAME: of the screen. The first one after the start of a machine sometimes fails: "could not create image from display"
picture() {
    for _ in $(seq 6); do
        screencapture -x "$OUT/$1.png" 2> "$WORK/screencapture.txt" && [ -s "$OUT/$1.png" ] && return
        sleep 2
    done
    fail "$1: no picture of the screen ($(cat "$WORK/screencapture.txt"))"
}

# check NAME TEXT ...: waits until every text is in the window, then takes the picture
check() {
    local name="$1" missing="" trouble=""
    shift
    for _ in $(seq 60); do
        missing=""
        trouble="$("$UI" text 2>&1 > "$OUT/$name.txt")"
        for t in "$@"; do grep -qF -- "$t" "$OUT/$name.txt" || missing="${missing} «${t}»"; done
        [ -z "$missing" ] && break
        sleep 0.5
    done
    sleep 1.5
    picture "$name"
    if ! pgrep -x "ΨView" > /dev/null; then fail "$name: ΨView is not running any more"
    elif [ -n "$missing" ]; then fail "$name: not in the window:${missing} ${trouble}"
    else note "passed $name"; fi
}

# show NAME "ARGUMENTS" TEXT ...
show() {
    local name="$1" arguments="$2"
    shift 2
    quit
    # shellcheck disable=SC2086
    open -n "$APP" --args -ApplePersistenceIgnoreState YES $arguments
    check "$name" "$@"
}

inside() {   # the controls that must be in view
    for control in "$@"; do
        trouble="$("$UI" inside "$control" 2>&1)" || fail "$trouble"
    done
}
press() { "$UI" press "$1" || fail "«${1}» cannot be pressed"; }
point() { "$UI" click "$@" || fail "«${1}» cannot be clicked"; sleep 0.5; }   # with the pointer; where: see uitool

show 01-welcome "" "Molecules and orbitals in 3D" "Open a File…" "Benzene" "Hydrogen atom"
for key in O S W; do "$UI" shortcut "$key" > /dev/null || fail "01-welcome: no menu item has the shortcut ⌘$key"; done
press "Benzene"
check 02-benzene "benzene" "Orbital 21 (HOMO)" "Electron density" "LUMO+3" "Isovalue"
inside "Molecule" "Orbital energy levels" "Isovalue"
point "Orbital energy levels" 0.28 0.24
press "90 %"
check 02b-level-clicked "Orbital 22 (LUMO)" "encloses 90 %"
press "Motion"
check 03-benzene-motion "Geometry optimisation (3)" "Step 3 of 3" "Normal modes" "cm⁻¹" "Playback"
point "Energy along the sequence" 0.05 0.5
check 03b-energy-clicked "Step 1 of 3"
point "Infrared spectrum" 0.22 0.5
check 03c-spectrum-clicked "Amplitude" "Arrows"
press "Molecule"
check 04-benzene-molecule "Coordinates (Å)" "Basis functions" "C₆H₆"
show 05-water-lumo-slice "-example water -show LUMO -slice YES" "Orbital 6 (LUMO)" "Molecular plane" "Offset"
press "Save Picture"
check 06-picture-sheet "Format" "PNG" "PDF" "SVG" "Rendering" "Ray (slow)" "Shape" "Size" "Transparent background" "Copy" "Save…" "4K – "

panel_is_open() { "$UI" text 2> /dev/null | grep -qxF "Save As:"; }
# save NAME EXTENSION: what the sheet is set to, through the save panel of the system, which gives the sandboxed application the
# right to write. The file goes to OUTPUT_FOLDER/NAME.EXTENSION.
save() {
    local saved=""
    touch "$WORK/before"
    press "Save…"
    # the panel comes when the picture is made, which takes long on a machine without a graphics card
    for _ in $(seq 180); do panel_is_open && break; sleep 0.5; done
    if ! panel_is_open; then
        picture "$1-panel"
        fail "$1: no save panel"
        return 1
    fi
    sleep 1
    picture "$1-panel"
    for _ in $(seq 5); do
        "$UI" press "Save" 2> /dev/null || osascript -e 'tell application "System Events" to keystroke return'
        sleep 2
        panel_is_open || break
    done
    for k in $(seq 240); do
        [ "$k" = 2 ] && picture "$1-working"
        saved="$(find ~ -maxdepth 3 -name "water*.$2" -newer "$WORK/before" -size +8k 2> /dev/null | head -n 1)"
        [ -n "$saved" ] && break
        sleep 0.5
    done
    if [ -z "$saved" ]; then
        fail "$1: no .$2 file was saved"
        return 1
    fi
    sleep 1
    mv "$saved" "$OUT/$1.$2"
}
# like NAME A B MOST: two pictures must not differ by more than MOST (of 255, on the average)
like() {
    local d
    d="$("$UI" compare "$2" "$3" 2>&1)"
    if awk -v d="$d" -v most="$4" 'BEGIN { exit !(d ~ /^[0-9.]+$/ && d + 0 <= most) }'; then note "passed $1 (differs by $d)"; else fail "$1: differs by $d, more than $4"; fi
}
# as the system shows it in the Finder: Quick Look draws PDF and SVG files with the code of Preview and Safari
quick_look() {
    qlmanage -t -s 1200 -o "$OUT" "$1" > "$WORK/qlmanage.txt" 2>&1
    [ -s "$1.png" ] || fail "Quick Look shows nothing of $(basename "$1"): $(tail -n 2 "$WORK/qlmanage.txt")"
}

# ---- PNG by the graphics card
if save 06b-png png; then
    seen="$("$UI" look "$OUT/06b-png.png")"
    case "$seen" in *x2160\ corner\ 255\ *) note "passed 06b-png ($seen)" ;; *) fail "06b-png: $seen" ;; esac
fi
# ---- the sheet follows the choices, and keeps them
press "Save Picture"
sleep 1
press "PDF"
check 06c-sheet-pdf "Vector" "Two columns – 17.4 × " "sharp at every size"
press "Ray (slow)"
check 06d-sheet-pdf-ray "The ray-traced picture" "4K – "
press "Vector"
"$UI" switch "Transparent background" || fail "the switch of the transparent background cannot be pressed"
sleep 0.5
# ---- PDF, a drawing without a background
save 06e-pdf pdf && quick_look "$OUT/06e-pdf.pdf"
check 06e-saved "Saved “water.pdf”"
# ---- SVG
press "Save Picture"
sleep 1
press "SVG"
save 06f-svg svg && quick_look "$OUT/06f-svg.svg"
# ---- PNG, ray-traced, without a background
press "Save Picture"
sleep 1
press "PNG"
press "Ray (slow)"
if save 06g-ray png; then
    seen="$("$UI" look "$OUT/06g-ray.png")"
    case "$seen" in *x2160\ corner\ 0\ middle\ 2[0-9][0-9]) note "passed 06g-ray ($seen)" ;; *) fail "06g-ray: $seen, not without a background" ;; esac
fi
[ -s "$OUT/06e-pdf.pdf.png" ] && [ -s "$OUT/06g-ray.png" ] && like 06e-pdf "$OUT/06e-pdf.pdf.png" "$OUT/06g-ray.png" 2.5
[ -s "$OUT/06f-svg.svg.png" ] && [ -s "$OUT/06g-ray.png" ] && like 06f-svg "$OUT/06f-svg.svg.png" "$OUT/06g-ray.png" 2.5
show 07-caffeine-potential-dark "-example caffeine -appearanceChoice dark" "Electrostatic potential. The surface encloses 99" "Potential on the surface"
show 08-formaldehyde-nodal-plane "-example formaldehyde -show LUMO -slice YES" "This is a nodal plane"
show 09-allyl-spin "-example allyl-radical" "Spin density. The surface encloses" "UHF canonical alpha orbitals"
show 10-ammonia-mode "-example ammonia-inversion" "Normal modes" "Arrows"
press "Pause"
sleep 1
inside "Play"
show 11-peroxide-scan "-example hydrogen-peroxide-torsion" "Relaxed scan" "Playback"
show 12-hydrogen "-example hydrogen" "Hydrogen atom" "3d z², ε = −0.05556" "Orbital energy levels"
inside "Molecule" "Orbital energy levels" "Isovalue"
show 13-measurement "-example water -show none -page molecule -atoms 1,0,2" "Angle H2–O1–H3" "104.17°"
press "Clear measurements"
point window 0.514 0.575   # the oxygen atom, then a hydrogen atom
point window 0.399 0.484
check 13b-atoms-clicked "Distance O1–H"

# files from the Finder: the first into the welcome page, the second into a window of its own
quit
cp "$HERE/../../examples/oxygen.out" "$WORK/from finder.out"
cp "$HERE/../../examples/inputs/formaldehyde.xyz" "$WORK/second.xyz"
printf 'no molecule in here\n' > "$WORK/bad.xyz"
open -a "$APP" "$WORK/from finder.out"
check 14-from-finder "from finder.out" "HOMO" "UHF canonical alpha orbitals"
open -a "$APP" "$WORK/second.xyz"
check 15-second-file "second.xyz" "from finder.out"
windows="$("$UI" windows)"
[ "$windows" = 2 ] || fail "15-second-file: $windows windows, not 2"
quit
open -a "$APP" "$WORK/bad.xyz"
check 16-unreadable-file "cannot be shown" "starts with the number of atoms"
quit

crashes="$(find ~/Library/Logs/DiagnosticReports -name '*View*' -newer "$UI" 2> /dev/null)"
if [ -n "$crashes" ]; then
    mkdir -p "$OUT/crashes"
    echo "$crashes" | while read -r report; do cp "$report" "$OUT/crashes/"; done
    fail "ΨView crashed: $crashes"
fi
note "$FAILED failed"
[ "$FAILED" = 0 ]
