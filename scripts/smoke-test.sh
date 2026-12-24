#!/bin/bash
# Starts Ampersand with new settings, without a window and without sound devices (a build
# machine has none), and checks that it opens its IAX port, that its web page answers 
# and that it speaks. Then it stops it.
#
#   scripts/smoke-test.sh <Ampersand.app> [<arch>]
set -uo pipefail
EXE=$1/Contents/MacOS/Ampersand
RUN=(); [ -n "${2:-}" ] && RUN=(arch "-$2")
DIR=$(mktemp -d)
LOG=$DIR/log.txt
PORT=${SMOKE_PORT:-8089}
# (offline: nothing of this reaches AllStarLink)
echo '{ "aslRegUrl": "http://127.0.0.1:9/", "aslStatUrl": "http://127.0.0.1:9/" }' > "$DIR/test.json"

fail=0
check() { if "${@:2}"; then echo "ok: $1"; else echo "FAIL: $1"; fail=1; fi; }

check "--version" ${RUN[@]+"${RUN[@]}"} "$EXE" --version

HOME=$DIR AMP_SOUND=OFF AMP_ASTDB_URL=OFF ${RUN[@]+"${RUN[@]}"} "$EXE" --console --config "$DIR/test.json" \
    --httpport $PORT --iaxport $((PORT - 3500)) > "$LOG" 2>&1 &
PID=$!
for i in $(seq 1 30); do
    curl -fs -o "$DIR/index.html" http://127.0.0.1:$PORT/ && break
    kill -0 $PID 2>/dev/null || break
    sleep 1
done
sleep 2
curl -s -o "$DIR/speech.wav" -d '{"text": "Node 2000 connected."}' http://127.0.0.1:$PORT/speech-preview

echo "----- log -----"; cat "$LOG"; echo "---------------"
check "it runs" kill -0 $PID
kill $PID 2>/dev/null
check "the web page answers" grep -qi "<html" "$DIR/index.html"
check "IAX port open" grep -q "Opened IAX connection on port $((PORT - 3500))" "$LOG"
check "log file" grep -q "AMP Mac" "$DIR/Library/Logs/Ampersand/Ampersand.log"
# (over half a second of 48K)
check "speech" test "$(stat -f %z "$DIR/speech.wav" 2>/dev/null || echo 0)" -gt 50000
rm -rf "$DIR"
exit $fail
