#!/usr/bin/env bash
# One command on the Mac: build, check signatures and architectures, validate the AU, run pluginval and the
# unit tests. Everything is written to check_report.txt at the repo root; paste that file back.
#
#   tools/mac_check.sh              # Release build (preset "mac")
#   tools/mac_check.sh mac-debug    # Debug build
#
# Written for the bash 3.2 that ships with macOS.
set -u
cd "$(dirname "$0")/.." || exit 1

PRESET="${1:-mac}"
REPORT="$PWD/check_report.txt"
BUILD="build/$PRESET"
FAILED=0

log() { printf '%s\n' "$*" >> "$REPORT"; }

run() {
    log ""
    log "\$ $*"
    "$@" >> "$REPORT" 2>&1
    local rc=$?
    log "-> exit $rc"
    if [ $rc -ne 0 ]; then FAILED=$((FAILED + 1)); fi
    return $rc
}

: > "$REPORT"
log "== mac_check $(date '+%Y-%m-%d %H:%M:%S'), preset $PRESET"
log "repo $(git rev-parse --short HEAD 2>/dev/null) ($(git rev-parse --abbrev-ref HEAD 2>/dev/null)), JUCE $(git -C external/JUCE describe --tags 2>/dev/null)"
log "$(sw_vers 2>/dev/null | tr '\n' ' ')"
log "$(uname -m), $(sysctl -n machdep.cpu.brand_string 2>/dev/null)"
log "$(xcodebuild -version 2>/dev/null | tr '\n' ' ')"
log "$(cmake --version 2>/dev/null | head -1), ninja $(ninja --version 2>/dev/null)"

if [ ! -f external/JUCE/CMakeLists.txt ]; then
    run git submodule update --init --recursive
fi

if ! run cmake --preset "$PRESET"; then
    echo "Configure failed. Report: $REPORT"
    exit 1
fi
if ! run cmake --build --preset "$PRESET"; then
    echo "Build failed. Report: $REPORT"
    exit 1
fi

NAME=$(sed -n 's/^PRODUCT_NAME:STRING=//p' "$BUILD/CMakeCache.txt")
ART=$(find "$BUILD" -type d -name "RoomMatchPlugin_artefacts" | head -1)
log ""
log "product: $NAME, artefacts: $ART"

for EXT in vst3 component app; do
    BUNDLE=$(find "$ART" -maxdepth 3 -type d -name "$NAME.$EXT" | head -1)
    if [ -z "$BUNDLE" ]; then
        log "MISSING: $NAME.$EXT"
        FAILED=$((FAILED + 1))
        continue
    fi
    run codesign --verify --strict --verbose=2 "$BUNDLE"
    run lipo -archs "$BUNDLE/Contents/MacOS/$NAME"
done

# The build copies the VST3 and AU into ~/Library/Audio/Plug-Ins. Restart the AU registry so auval sees the new build.
killall -9 AudioComponentRegistrar > /dev/null 2>&1
sleep 2
run auval -v aufx Arm1 Iaud

PLUGINVAL=""
for CANDIDATE in "/Applications/pluginval.app/Contents/MacOS/pluginval" "$(command -v pluginval 2>/dev/null)"; do
    if [ -n "$CANDIDATE" ] && [ -x "$CANDIDATE" ]; then
        PLUGINVAL="$CANDIDATE"
        break
    fi
done
if [ -n "$PLUGINVAL" ]; then
    # pluginval 2 takes the plugin as an argument and has no --validate-in-process; 1.x needs both flags.
    if "$PLUGINVAL" --version 2>/dev/null | grep -q -- "- 1\."; then
        run "$PLUGINVAL" --strictness-level 5 --validate-in-process --output-dir "$BUILD/pluginval" \
            --validate "$HOME/Library/Audio/Plug-Ins/VST3/$NAME.vst3"
    else
        run "$PLUGINVAL" --strictness-level 5 --output-dir "$BUILD/pluginval" "$HOME/Library/Audio/Plug-Ins/VST3/$NAME.vst3"
    fi
else
    log ""
    log "pluginval not found (put pluginval in /Applications to include it)"
fi

run ctest --preset "$PRESET"

log ""
log "== $FAILED step(s) failed"
echo "Done: $FAILED step(s) failed. Report: $REPORT"
echo "Next: open $(find "$ART" -maxdepth 3 -type d -name "$NAME.app" | head -1), and load $NAME in REAPER and Logic/GarageBand."
