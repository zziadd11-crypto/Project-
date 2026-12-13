#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
BIN_DIR="$ROOT_DIR/bin"
DISPLAY_NUM=":99"
XVFB_PID=""
SRV_PID=""
NET_GUI_1=""
NET_GUI_2=""
SHM_GUI_1=""
SHM_GUI_2=""

cleanup() {
    for p in "$NET_GUI_1" "$NET_GUI_2" "$SHM_GUI_1" "$SHM_GUI_2" "$SRV_PID" "$XVFB_PID"; do
        if [[ -n "${p:-}" ]] && kill -0 "$p" 2>/dev/null; then
            kill -TERM "$p" 2>/dev/null || true
            wait "$p" 2>/dev/null || true
        fi
    done
}
trap cleanup EXIT

echo "=== GUI INTEGRATION TESTS (GTK+ 3 ON XVFB) ==="

Xvfb "$DISPLAY_NUM" -screen 0 1280x800x24 >/tmp/xvfb_test.log 2>&1 &
XVFB_PID=$!
sleep 1
export DISPLAY="$DISPLAY_NUM"

# 1. Launch TCP Server on port 5566
"$BIN_DIR/network_server" 5566 >/tmp/gui_test_server.log 2>&1 &
SRV_PID=$!
sleep 0.5

# 2. Launch two Network Chat GTK+ 3 GUI instances and auto-connect them to 127.0.0.1:5566
"$BIN_DIR/network_chat_gui" --username "AliceGUI" --ip "127.0.0.1" --port "5566" --autoconnect >/tmp/net_gui1.log 2>&1 &
NET_GUI_1=$!
"$BIN_DIR/network_chat_gui" --username "BobGUI" --ip "127.0.0.1" --port "5566" --autoconnect >/tmp/net_gui2.log 2>&1 &
NET_GUI_2=$!
sleep 1.2

NET_WIN_COUNT=$(xwininfo -root -tree | grep -c "OS Project — Network Chat" || true)
if [[ "$NET_WIN_COUNT" -ge 2 ]] && kill -0 "$NET_GUI_1" && kill -0 "$NET_GUI_2"; then
    echo "[PASS] GUI Test 1: Two Network Chat GTK+ 3 windows launched, rendered, and connected concurrently"
else
    echo "[FAIL] GUI Test 1: Expected 2 Network Chat windows, found $NET_WIN_COUNT"
    xwininfo -root -tree || true
    exit 1
fi

if grep -q "AliceGUI" /tmp/gui_test_server.log && grep -q "BobGUI" /tmp/gui_test_server.log; then
    echo "[PASS] GUI Test 2: Network Chat GUIs completed real TCP JOIN handshake with server"
else
    echo "[FAIL] GUI Test 2: Server log missing GUI client joins"
    cat /tmp/gui_test_server.log
    exit 1
fi

# 3. Launch two Shared Memory Chat GTK+ 3 GUI instances and auto-join them
SHM_TEST_SEG="/os_chat_gui_test_$$"
"$BIN_DIR/shm_chat_gui" --username "Proc1GUI" --shm "$SHM_TEST_SEG" --autojoin >/tmp/shm_gui1.log 2>&1 &
SHM_GUI_1=$!
sleep 0.5
"$BIN_DIR/shm_chat_gui" --username "Proc2GUI" --shm "$SHM_TEST_SEG" --autojoin >/tmp/shm_gui2.log 2>&1 &
SHM_GUI_2=$!
sleep 1.0

SHM_WIN_COUNT=$(xwininfo -root -tree | grep -c "OS Project — Shared Memory Chat" || true)
if [[ "$SHM_WIN_COUNT" -ge 2 ]] && kill -0 "$SHM_GUI_1" && kill -0 "$SHM_GUI_2"; then
    echo "[PASS] GUI Test 3: Two Shared Memory Chat GTK+ 3 windows launched and attached simultaneously"
else
    echo "[FAIL] GUI Test 3: Expected 2 Shared Memory Chat windows, found $SHM_WIN_COUNT"
    xwininfo -root -tree || true
    exit 1
fi

if [[ -e "/dev/shm$SHM_TEST_SEG" ]]; then
    echo "[PASS] GUI Test 4: Real POSIX shared memory segment created in /dev/shm by GUI process"
else
    echo "[FAIL] GUI Test 4: Shared memory segment /dev/shm$SHM_TEST_SEG missing"
    exit 1
fi

# Clean up GUI processes gracefully via X11/SIGTERM
kill -TERM "$NET_GUI_1" "$NET_GUI_2" "$SHM_GUI_1" "$SHM_GUI_2" "$SRV_PID" 2>/dev/null || true
wait "$NET_GUI_1" "$NET_GUI_2" "$SHM_GUI_1" "$SHM_GUI_2" "$SRV_PID" 2>/dev/null || true
NET_GUI_1="" ; NET_GUI_2="" ; SHM_GUI_1="" ; SHM_GUI_2="" ; SRV_PID=""

# Clean up test segment if SIGTERM didn't trigger GTK delete-event (expected since SIGTERM terminates process)
rm -f "/dev/shm$SHM_TEST_SEG" "/dev/shm/sem.sem_mtx_"* "/dev/shm/sem.sem_ntf_"* 2>/dev/null || true

echo "ALL GUI INTEGRATION TESTS PASSED."
