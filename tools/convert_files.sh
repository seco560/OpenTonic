#!/bin/sh
# Converts your own copy of the game into everything Open Tonic needs in files/out/ (docs/BUILD.md steps 3-6):
# textures and loading screens, levels (.ttlv + .ttai), music, sound effects, the intro movie and the app icon.
# Either game, or both, whichever files/sources holds (docs/BUILD.md step 2):
#   the Retail Edition: its installed GAMEDATA in files/sources/GAMEDATA -> everything above;
#   the Special Edition: its disc image anywhere under files/sources (or files/sources/se from an earlier run) -> its
#     levels in files/out/se (docs/SE.md). They borrow Ed from the retail levels: without retail they have no Ed
#     (Tonic Viewer only), and there is no music, sound or intro (those come from the retail install).
# macOS and Linux alike; only the intro's encoding differs:
#   macOS:  video/intro.mp4 (HEVC, for the Swift app's AVFoundation)
#   other:  video/intro.mpg (MPEG-1, for the SDL build's pl_mpeg)
# A re-run only redoes what is missing or was made by code that has changed since: levels by the converter stamp they
# carry, the other steps by the stamp of their code recorded in files/out/.stamps (comments don't count, so editing
# them redoes nothing). --force redoes everything. Builds nothing: tools/install_macos.sh and tools/install_linux.sh
# run this, then build and install the app (or run it from the repo: swift run -c release OpenTonic / make -C sdl).
# Usage (from the repo root): tools/convert_files.sh [--force] [--check]
#   --check     also run the core's headless checks afterwards (make -C core check mechcheck)
# Needs python3; music and sound effects need vgmstream-cli (PATH or tools/bin/; macOS: brew install vgmstream; Linux:
# the official prebuilt, see docs/SDL3.md), the icon ffmpeg, the intro both. All optional.
# Never commit or share files/out/: it holds converted Ubisoft assets.
set -e
FORCE=0
CHECK=0
for a in "$@"; do
  case "$a" in
    --force) FORCE=1 ;;
    --check) CHECK=1 ;;
    *) echo "usage: tools/convert_files.sh [--force] [--check]" >&2; exit 2 ;;
  esac
done

SRC=files/sources
OUT=files/out
LEVELS="$SRC/GAMEDATA/WORLD/LEVELS"
SOUND="$SRC/GAMEDATA/WORLD/SOUND"
PATH="$PATH:$(pwd)/tools/bin"
if [ "$(uname)" = Darwin ]; then INTRO=mp4; VGM_HINT="brew install vgmstream"
else INTRO=mpg; VGM_HINT="see docs/SDL3.md"; fi

# ---- prerequisites: which games are there ----
[ -e tools/ttre/__main__.py ] || { echo "run this from the repository root" >&2; exit 1; }
command -v python3 >/dev/null 2>&1 || { echo "missing: python3 (see docs/BUILD.md, step 1)" >&2; exit 1; }
# Retail: all four, or none (a part of them is a bad copy, said so).
RETAIL=0 present=0 missing=""
for f in "$LEVELS" "$SOUND" "$SRC/GAMEDATA/Textures.cnt" "$SRC/GAMEDATA/Vignette.cnt"; do
  if [ -e "$f" ]; then present=$((present + 1)); else missing="$missing $f"; fi
done
if [ "$present" = 4 ]; then RETAIL=1
elif [ "$present" != 0 ]; then
  echo "incomplete retail copy, missing:$missing (copy the game's whole GAMEDATA folder to $SRC/GAMEDATA, see docs/BUILD.md step 2)" >&2
  exit 1
fi
# Special Edition: extracted before, or a disc image to read (tools/ttre/se.py).
SE_SRC="$SRC/se"
SE_OUT="$OUT/se"
SE=0 SE_DISC=""
if [ ! -d "$SE_SRC/GAMEDATA" ] || [ "$FORCE" = 1 ]; then
  SE_DISC=$(python3 -c 'from tools.ttre import se; print(se.find_disc() or "")')
fi
{ [ -d "$SE_SRC/GAMEDATA" ] || [ -n "$SE_DISC" ]; } && SE=1
if [ "$RETAIL" = 0 ] && [ "$SE" = 0 ]; then
  echo "no game found in $SRC: copy the retail game's GAMEDATA folder to $SRC/GAMEDATA, and/or put the Special" >&2
  echo "Edition's disc image (e.g. Tt.bin) anywhere under $SRC (docs/BUILD.md step 2)" >&2
  exit 1
fi
echo "== found: $([ "$RETAIL" = 1 ] && echo "Retail Edition")$([ "$RETAIL$SE" = 11 ] && echo " + ")$([ "$SE" = 1 ] && echo "Special Edition")"
# The apps look for files/out/ttlv (their levels folder) even when only the Special Edition is converted.
mkdir -p "$OUT/ttlv"
has() { command -v "$1" >/dev/null 2>&1; }

need() { [ "$FORCE" = 1 ] || [ ! -e "$1" ]; }  # true when $1 has to be (re)made

# The steps other than the levels record the stamp of the code that made their output (tools/ttre/chunks.py
# `stamp`: tools/ttre modules and their imports, scripts) in files/out/.stamps/<step>.
#   outdated STEP OUTPUT INPUT...  true when OUTPUT is missing or its code changed (then `record STEP` once it is made).
# An output made before these records existed is taken as current, as this script always did: its record is written.
STAMPS="$OUT/.stamps"
outdated() {
  step=$1 target=$2
  shift 2
  STEP_STAMP=$(python3 -m tools.ttre.chunks --inputs "$@")
  need "$target" && return 0
  if [ ! -e "$STAMPS/$step" ]; then record "$step"; return 1; fi
  [ "$(cat "$STAMPS/$step")" != "$STEP_STAMP" ]
}
record() { mkdir -p "$STAMPS"; echo "$STEP_STAMP" > "$STAMPS/$1"; }

# A .cnt archive into a folder: extracted next to it and swapped in when complete, so an interrupted run never leaves
# a half folder that later runs take as done.
extract() {
  rm -rf "$2.partial"
  python3 -m tools.ttre cnt-extract "$1" "$2.partial" --png
  rm -rf "$2"
  mv "$2.partial" "$2"
}

# Levels (both editions) carry the converter's stamp, each edition its own (tools/ttre/chunks.py KINDS: only the code
# that exports it counts): stale FILE [STAMP] when a file's differs from the current retail one (or STAMP).
STAMP=$(python3 -m tools.ttre.chunks --kind retail)
SE_STAMP=$(python3 -m tools.ttre.chunks --kind se)
stale() { [ "$(python3 -c 'import sys; from tools.ttre.chunks import file_stamp; print(file_stamp(sys.argv[1]))' "$1")" != "${2:-$STAMP}" ]; }

if [ "$RETAIL" = 0 ]; then echo "== retail edition: not in $SRC (skip textures, levels, music, sounds, intro)"; else
# ---- 3. textures and loading screens ----
if outdated textures "$OUT/Textures" cnt gf; then
  echo "== textures"
  extract "$SRC/GAMEDATA/Textures.cnt" "$OUT/Textures"
  record textures
else echo "== textures: current (skip)"; fi
if outdated vignettes "$OUT/Vignette" cnt gf; then
  echo "== loading screens"
  extract "$SRC/GAMEDATA/Vignette.cnt" "$OUT/Vignette"
  record vignettes
else echo "== loading screens: current (skip)"; fi

# ---- 4. levels (.ttlv + .ttai from the same run) ----
# Re-exported when either file is missing or carries another converter stamp (a hash of the converter's code,
# tools/ttre/chunks.py): an older file may not load in the app ("re-run the conversion") or load with outdated data.
# A level the AI export fails for has no .ttai (an older one would not match the new .ttlv); that is recorded under
# the stamp as .stamps/noai-<level>, so it isn't retried until the converter changes.
ai_current() { { [ -e "$2" ] && ! stale "$2"; } || [ "$(cat "$STAMPS/noai-$1" 2>/dev/null)" = "$STAMP" ]; }
mkdir -p "$OUT/ttlv"
missing_tex=""
current=0
for l in $(ls "$LEVELS" | grep -v '\.'); do
  t="$OUT/ttlv/$l.ttlv" a="$OUT/ttlv/$l.ttai"
  if need "$t" || stale "$t" || ! ai_current "$l" "$a"; then
    line=$(python3 -m tools.ttre level-ttlv "$l" "$t" 2>/dev/null | grep '^wrote' || true)
    case "$line" in
      *" 0 not found"*) ;;
      "") echo "level $l: export failed (run: python3 -m tools.ttre level-ttlv $l $t)" >&2; exit 1 ;;
      *) missing_tex="$missing_tex $l" ;;
    esac
    if python3 -m tools.ttre level-ttai "$l" "$a" >/dev/null 2>&1; then
      rm -f "$STAMPS/noai-$l"
    else
      rm -f "$a"
      mkdir -p "$STAMPS"
      echo "$STAMP" > "$STAMPS/noai-$l"
      echo "level $l: no Ed AI (simple controller only; run: python3 -m tools.ttre level-ttai $l $a)"
    fi
    if stale "$t" || { [ -e "$a" ] && stale "$a"; }; then
      echo "level $l: still not current after its export" >&2; exit 1
    fi
    echo "== level $l"
  else current=$((current + 1)); fi
done
[ "$current" = 0 ] || echo "== levels: $current current (skip)"
[ -z "$missing_tex" ] || echo "warning: textures not found in:$missing_tex (were the textures extracted first? letter case?)" >&2

fi  # retail

# ---- 4b. the Special Edition (optional; tools/ttre/se.py, docs/SE.md) ----
# Its disc image (Tt.bin, or an .iso) anywhere under files/sources, two folders deep at most: GAMEDATA and its exe are
# copied to files/sources/se once, then its textures, loading screens and levels go to files/out/se (ttlv, Textures,
# Vignette). Its levels are played with the retail Ed, borrowed from the retail level of the same name (step 4).
if [ -n "$SE_DISC" ]; then
  echo "== special edition: reading $SE_DISC"
  python3 -m tools.ttre se-extract "$SE_DISC"
fi
if [ "$SE" = 0 ] || [ ! -d "$SE_SRC/GAMEDATA" ]; then
  echo "== special edition: no disc image under $SRC (optional, skip)"
else
  if outdated se-textures "$SE_OUT/Textures" cnt gf; then
    echo "== special edition: textures"
    extract "$(python3 -c 'import sys; from tools.ttre.sna import find_file; print(find_file(sys.argv[1]))' "$SE_SRC/GAMEDATA/Textures.cnt")" "$SE_OUT/Textures"
    record se-textures
  else echo "== special edition: textures current (skip)"; fi
  if outdated se-vignettes "$SE_OUT/Vignette" cnt gf se; then
    echo "== special edition: loading screens"
    extract "$(python3 -c 'import sys; from tools.ttre.sna import find_file; print(find_file(sys.argv[1]))' "$SE_SRC/GAMEDATA/Vignette.cnt")" "$SE_OUT/Vignette"
    record se-vignettes
  else echo "== special edition: loading screens current (skip)"; fi
  # Under the level names (ski -> Totalski, ...): every run, it is quick and a missed run would leave none.
  # Outro has none on the disc: the retail picture of that name stands in (se.name_vignettes).
  [ -d "$SE_OUT/Vignette/Level" ] && python3 -m tools.ttre se-vignettes "$SE_OUT/Vignette/Level" "$OUT/Vignette/Level" >/dev/null
  mkdir -p "$SE_OUT/ttlv"
  se_current=0
  python3 -m tools.ttre se-levels > "$SE_OUT/levels.tsv"
  while IFS="$(printf '\t')" read -r l name; do
    t="$SE_OUT/ttlv/$name.ttlv" a="$SE_OUT/ttlv/$name.ttai"
    if need "$t" || stale "$t" "$SE_STAMP" || { [ -e "$a" ] && stale "$a" "$SE_STAMP"; }; then
      line=$(python3 -m tools.ttre se-ttlv "$l" "$t" 2>/dev/null | grep '^wrote' || true)
      [ -n "$line" ] || { echo "special edition level $l: export failed (run: python3 -m tools.ttre se-ttlv $l $t)" >&2; exit 1; }
      [ -e "$a" ] || echo "special edition level $name: no Ed (no retail $name to borrow him from: Tonic Viewer only)"
      echo "== special edition level $name"
    else se_current=$((se_current + 1)); fi
  done < "$SE_OUT/levels.tsv"
  [ "$se_current" = 0 ] || echo "== special edition levels: $se_current current (skip)"
fi

if [ "$RETAIL" = 1 ]; then  # music, sounds and the intro come from the retail install
# ---- 5. music ----
# files/out/audio/music.tsv is yours to edit (both apps read it). It is replaced by tools/music.tsv only when that
# changed (comment lines aside) or with --force, the previous one kept as music.tsv.bak. Every track it names is
# converted when missing (as .wav; a .m4a of it counts as present, and the table names whichever file there is).
M="$OUT/audio/music"
TABLE="$OUT/audio/music.tsv"
if ! has vgmstream-cli; then
  echo "== music: vgmstream-cli not found (optional, skip; $VGM_HINT)"
else
  mkdir -p "$M"
  if outdated music "$TABLE" tools/music.tsv; then
    if [ -e "$TABLE" ] && ! cmp -s tools/music.tsv "$TABLE"; then cp "$TABLE" "$TABLE.bak"; echo "== music: table updated (yours: $TABLE.bak)"; fi
    cp tools/music.tsv "$TABLE"
    record music
  fi
  made=0
  for t in $(grep -v '^#' "$TABLE" | cut -f2 | sort -u | grep .); do
    b=${t%.*}
    if [ "$FORCE" = 0 ] && { [ -e "$M/$b.wav" ] || [ -e "$M/$b.m4a" ]; }; then continue; fi
    case "$b" in
      Bnk_*_*) ;;
      *) echo "music: $M/$t missing (not a Bnk_<bank>_<subsong> track to convert)" >&2; continue ;;
    esac
    bank=${b%_*}; sub=${b##*_}
    # The table spells banks Bnk_<n>; the install mixes case (Bnk_0.bnm, BNK_200.BNM), so match case-insensitively.
    src=$(find "$SOUND" -maxdepth 1 -iname "$bank.bnm" | head -n 1)
    if [ -z "$src" ]; then echo "music: no $bank.bnm in $SOUND" >&2; continue; fi
    echo "== music $b.wav"
    vgmstream-cli -l 1 -f 0 -s "$sub" -o "$M/$b.wav" "$src" >/dev/null
    made=$((made + 1))
  done
  # Each entry names the file that is there (.wav, else a .m4a made from it).
  awk -F'\t' -v OFS='\t' -v dir="$M" '
    /^#/ || NF < 2 || $2 == "" { print; next }
    { b = $2; sub(/\.[^.]*$/, "", b)
      if (system("test -e \"" dir "/" $2 "\"") != 0) {
        if (system("test -e \"" dir "/" b ".wav\"") == 0) $2 = b ".wav"
        else if (system("test -e \"" dir "/" b ".m4a\"") == 0) $2 = b ".m4a"
      }
      print }' "$TABLE" > "$TABLE.new"
  if cmp -s "$TABLE.new" "$TABLE"; then rm -f "$TABLE.new"; else mv "$TABLE.new" "$TABLE"; fi
  [ "$made" != 0 ] || echo "== music: current (skip)"
fi

# ---- 5a. sound effects (Ed's: the global sound events) ----
if ! has vgmstream-cli; then
  echo "== sound effects: vgmstream-cli not found (optional, skip)"
elif outdated sfx "$OUT/audio/sfx/events.tsv" sfx; then
  echo "== sound effects"
  if python3 -m tools.ttre.sfx "$OUT/audio/sfx"; then record sfx; else echo "sound effects: failed (skipped)" >&2; fi
else echo "== sound effects: current (skip)"; fi

# ---- 5c. the progress survey: who tests, gives and takes each power and save value (the debug menu shows it) ----
if outdated progress "$OUT/ttlv/progress.ttpg" progress; then
  if python3 -m tools.ttre.progress "$OUT"; then record progress; else echo "progress survey: failed (skipped)" >&2; fi
else echo "== progress survey: current (skip)"; fi

# ---- 5d. the HUD: the game's texts, its fonts and their glyphs drawn into one atlas (docs/ENGINE.md "The HUD") ----
if [ "$RETAIL" = 1 ]; then
  if outdated hud "$OUT/ttlv/hud.tthd" hud; then
    if python3 -m tools.ttre.hud "$OUT"; then record hud; else echo "HUD: failed (skipped)" >&2; fi
  else echo "== HUD: current (skip)"; fi
  # ---- 5f. Ed's skins (port, the main menu's CUSTOMIZATION; tools/ttre/skins.py): his textures recoloured by code ----
  if outdated skins "$OUT/Skins" skins; then
    if python3 -m tools.ttre.skins "$OUT"; then record skins; else echo "skins: failed (skipped)" >&2; fi
  else echo "== skins: current (skip)"; fi
  # ---- 5e. the main menu: its fonts, the game's menu texts, the space backgrounds, Ed in each skin turning (docs/ENGINE.md
  # "The menus"; the previews are drawn from bar's Ed and the converted textures) ----
  if outdated menu "$OUT/ttlv/menu.ttmn" menu; then
    if python3 -m tools.ttre.menu "$OUT"; then record menu; else echo "menu: failed (skipped)" >&2; fi
  else echo "== menu: current (skip)"; fi
fi

# ---- 5b. intro movie (needs the disc's Videos folder) ----
if [ ! -e "$SRC/Videos/EDPROL.AVI" ]; then echo "== intro movie: $SRC/Videos/EDPROL.AVI not found (optional, skip)"
elif ! has ffmpeg || ! has vgmstream-cli; then echo "== intro movie: needs ffmpeg and vgmstream-cli (optional, skip)"
elif outdated "intro-$INTRO" "$OUT/video/intro.$INTRO" tools/make_intro.sh; then
  echo "== intro movie (intro.$INTRO, a few minutes)"
  tools/make_intro.sh "$INTRO"
  record "intro-$INTRO"
else echo "== intro movie: current (skip)"; fi

fi  # retail

# ---- 5g. the Special Edition's sound effects and music: its own banks, its rows at the end of events.tsv, its themes as
# audio/music/se_*.wav (tools/ttre/se_sound.py; docs/SE.md "Music"). After 5a, which writes that file anew and leaves
# them out ----
if [ "$SE" = 1 ] && [ -d "$SE_SRC/GAMEDATA" ] && has vgmstream-cli; then
  if outdated se-sound "$OUT/audio/sfx/events.tsv" se_sound || ! grep -q "$(printf '\t')se[0-9]*_" "$OUT/audio/sfx/events.tsv"; then
    echo "== special edition: sound effects and music"
    if python3 -m tools.ttre.se_sound "$OUT/audio/sfx"; then record se-sound
    else echo "special edition sound effects: failed (skipped)" >&2; fi
  else echo "== special edition: sound effects current (skip)"; fi
fi

# ---- 6. app icon ----
if [ ! -e "$SRC/icon_ED.ICO" ]; then echo "== icon: $SRC/icon_ED.ICO not found (optional, skip)"
elif ! has ffmpeg; then echo "== icon: ffmpeg not found (optional, skip)"
elif [ "$FORCE" = 0 ] && [ ! -e "$OUT/icon/OpenTonic.png" ] && [ -e "$OUT/icon/TonicViewer.png" ]; then
  echo "== icon: TonicViewer.png present (skip; the apps use it)"
elif outdated icon "$OUT/icon/OpenTonic.png" tools/make_icon.sh; then
  echo "== icon"
  tools/make_icon.sh
  record icon
else echo "== icon: current (skip)"; fi

# ---- 6b. SSX Tricky courses (custom layer: your own PS2 disc image, an .iso under files/sources; tools/ttre/ssx.py),
# ridden by the retail skier, so they need Totalski converted first ----
if [ -z "$(python3 -c 'from tools.ttre import ssx; print(ssx.find_iso() or "")' 2>/dev/null)" ]; then
  echo "== SSX Tricky courses: no disc image (optional, skip)"
elif [ ! -e "$OUT/ttlv/Totalski.ttlv" ]; then echo "== SSX Tricky courses: need the retail Totalski (skip)"
elif outdated ssx "$OUT/ttlv/SSX_AlohaIceJam.ttlv" ssx; then
  echo "== SSX Tricky courses conversion"
  if python3 -m tools.ttre.ssx all; then record ssx; else echo "SSX Tricky courses: failed (skipped)" >&2; fi
else echo "== SSX Tricky courses: current (skip)"; fi

# ---- 6c. the custom layer's glTF imports (tools/ttre/imports.py: LibertyCity2001 from the GTA III map under
# files/sources/GLTF Imports), redone only when missing or changed; Ed comes from bar ----
[ -e "$OUT/ttlv/bar.ttlv" ] && python3 -m tools.ttre.imports "$OUT"

# ---- 6d. Crazy Town (custom layer: the Special Edition's cut level, rebuilt from its textures; tools/ttre/crazytown.py),
# needs the Special Edition's textures (step 4b) and the retail bar (Ed); redone only when its record changes ----
python3 -m tools.ttre.crazytown "$OUT" || echo "Crazy Town: failed (skipped)" >&2

# ---- 7. the custom layer: our own edits on top of the levels (tools/ttre/custom.py; every run, it is quick) ----
python3 -m tools.ttre.custom "$OUT"

# ---- 8. the original demo tapes (Replays' button; tools/ttre/demos.py; every run, it is quick) ----
[ "$RETAIL" = 1 ] && python3 -m tools.ttre.demos "$SRC" "$OUT"

# ---- checks ----
if [ "$CHECK" = 1 ]; then
  echo "== core checks"
  make -C core check mechcheck
fi
if [ "$(uname)" = Darwin ]; then
  echo "done: run with 'swift run -c release OpenTonic', or install the app with tools/install_macos.sh"
else
  echo "done: build with 'make -C sdl' and run sdl/build/opentonic, or install it with tools/install_linux.sh"
fi
