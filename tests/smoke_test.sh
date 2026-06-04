#!/usr/bin/env bash
set -euo pipefail

PORT=19090
WAL=/tmp/threadvault_test_$$.log
SERVER_LOG=/tmp/threadvault_server_$$.out
rm -f "$WAL" "$SERVER_LOG"

./threadvault-server "$PORT" "$WAL" 3 > "$SERVER_LOG" 2>&1 &
SERVER_PID=$!
trap 'kill $SERVER_PID 2>/dev/null || true; rm -f "$WAL" "$SERVER_LOG"' EXIT
sleep 1

./threadvault-client 127.0.0.1 "$PORT" SET course systems | grep -q "OK"
./threadvault-client 127.0.0.1 "$PORT" GET course | grep -q "VALUE systems"
./threadvault-client 127.0.0.1 "$PORT" STATS | grep -q "STATS"
./threadvault-client 127.0.0.1 "$PORT" DEL course | grep -q "OK"
./threadvault-client 127.0.0.1 "$PORT" GET course | grep -q "NOT_FOUND"

kill "$SERVER_PID"
wait "$SERVER_PID" 2>/dev/null || true
trap - EXIT
rm -f "$WAL" "$SERVER_LOG"

echo "All ThreadVault smoke tests passed."
