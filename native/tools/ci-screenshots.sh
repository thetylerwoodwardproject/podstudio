#!/bin/bash
# Draws each screen with the app's own offscreen --screenshot mode (no window, no screen access), the same set the Windows job takes,
# then checks the pictures aren't blank and prints a few into the log as small JPEGs so they can be read from there.
#
#   ci-screenshots.sh <PodStudio binary> <output folder>
set -euo pipefail
BIN="$1"; OUT="$2"
mkdir -p "$OUT"
export PODSTUDIO_DEMO=1          # canned signal and Buzzsprout answers
export PODSTUDIO_NULL_AUDIO=1    # a runner has no sound hardware

shot() { local name="$1"; shift; "$BIN" --screenshot "$OUT/$name.png" --size 1140x700 "$@"; echo "took $name"; }

for p in 0 1 2 3 4 5; do shot "page$p-dark-open" --page "$p" --theme dark --sidebar open; done
shot page0-light-open --page 0 --theme light --sidebar open
shot page1-light-open --page 1 --theme light --sidebar open
shot page0-dark-collapsed --page 0 --theme dark --sidebar collapsed
shot page0-dark-open-end --page 0 --theme dark --sidebar open --scroll bottom
shot page1-dark-open-adv --page 1 --theme dark --sidebar open --mic advanced
shot page1-dark-open-adv-end --page 1 --theme dark --sidebar open --mic advanced --scroll bottom
PODSTUDIO_DEMO_NOMIC=1 shot page0-dark-nomic --page 0 --theme dark --sidebar open      # the "connect your PodMic" screen, which sits over the cards
shot page0-dark-open-2x --page 0 --theme dark --sidebar open --retina        # drawn at 2x, as on a retina screen

"${PYTHON:-python3}" "$(dirname "$0")/check-screenshots.py" "$OUT"

# a few as JPEGs in the log, in the same markers the Windows job uses
for n in page0-dark-nomic page0-dark-open page0-dark-open-2x page0-dark-open-end page1-dark-open-adv page2-dark-open page0-light-open page0-dark-collapsed; do
  size=900; [ "$n" = page0-dark-open-2x ] && size=1300       # the retina one needs more pixels to judge sharpness
  sips -s format jpeg -s formatOptions 70 -Z "$size" "$OUT/$n.png" --out "$OUT/$n.jpg" > /dev/null
  python3 - "$OUT/$n.jpg" "$n" <<'PY'
import base64, sys
b = base64.b64encode(open(sys.argv[1], 'rb').read()).decode()
print(f"SCREENSHOT-BEGIN {sys.argv[2]} {len(b)}")
for i in range(0, len(b), 2000): print(b[i:i+2000])
print(f"SCREENSHOT-END {sys.argv[2]}")
PY
done
