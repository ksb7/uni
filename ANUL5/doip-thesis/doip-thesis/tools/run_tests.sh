#!/usr/bin/env bash
# Starts the server on a private port, runs the tester, stops the server.
set -u
cd "$(dirname "$0")/.."
PORT="${PORT:-13400}"

./build/doip_server -p "$PORT" -a 127.0.0.1 &
SRV=$!
trap 'kill $SRV 2>/dev/null; wait $SRV 2>/dev/null' EXIT
sleep 0.3

python3 tools/tester.py --host 127.0.0.1 --port "$PORT"
