#!/bin/bash
# Runs the app in the emulator against a fake Claude server and saves screenshots.
# Usage: scripts/emulator.sh [emery|gabbro|flint] [output folder]
# Needs a display; without one, start Xvfb and set DISPLAY first.
set -euo pipefail
platform=${1:-emery}
out=$(realpath -m "${2:-build/screenshots}")
port=$((8700 + RANDOM % 200))
root=$(cd "$(dirname "$0")/.." && pwd)
work=$(mktemp -d)
export PEBBLE_EMULATOR=$platform
mkdir -p "$out"

python3 "$root/test/fake_claude.py" "$port" > "$out/$platform-requests.log" &
server=$!
trap 'kill $server 2>/dev/null || true; rm -rf "$work"' EXIT

# Build a copy that has a key and talks to the fake server.
cp -r "$root"/{package.json,wscript,src,node_modules} "$work"
cd "$work"
sed -i "s#https://api.anthropic.com#http://127.0.0.1:$port#" src/pkjs/claude.js
sed -i "1i if (localStorage.getItem('run') !== '$port') { localStorage.clear(); localStorage.setItem('run', '$port'); }\nlocalStorage.setItem('clay-settings', JSON.stringify({ApiKey: 'test', QuickPrompt1: 'A long answer', QuickPrompt2: 'Use a bad key', QuickPrompt3: 'Weather?'}));" src/pkjs/index.js
pebble build > build.log 2>&1 || { cat build.log; exit 1; }

# A cold emulator can drop the first connection, so try twice.
install() { timeout 60 pebble install 2>&1 | tail -1 || timeout 60 pebble install 2>&1 | tail -1; }
shot() { sleep "${2:-1}"; timeout 10 pebble screenshot --no-open "$out/$platform-$1.png" > /dev/null 2>&1; }
press() { timeout 10 pebble emu-button click "$@" > /dev/null 2>&1; }
# Opens the menu and picks an entry: 0 is "New chat", then the quick prompts.
pick() {
  press select --duration 800; sleep 1
  if [ "$1" -gt 0 ]; then press down --repeat "$1"; fi
  press select
}

install
shot 1-home 3

# The transcription server answers about 4 seconds after the watch starts listening.
timeout 12 pebble transcribe "What's the slow weather like today" > /dev/null 2>&1 &
sleep 1; press select
shot 2-dictated 6
press select
shot 3-thinking 1
shot 4-answer 7
press down
shot 5-scrolled

press select --duration 800
shot 6-menu
press back
pick 1
press down --repeat 3
shot 7-long-answer 2
pick 2
shot 8-error 2

# Leaving and reopening shows the last completed exchange; a new chat forgets it.
press back; sleep 1
install
shot 9-restored 4
pick 0
shot 10-new-chat
pick 3
sleep 2
cat "$out/$platform-requests.log"
