#!/bin/sh
# Which crosspoint.conf lines each launcher takes. crosspoint.conf can sit on
# the shared drive (anyone with a USB cable can write it), so only the
# documented settings are taken: an allow list, not a deny list. Runs the
# block between the "conf filter" markers of each launcher with a hostile
# conf and checks what ends up in the environment.
# Run: dash tests/launcher_conf_test.sh
set -u
cd "$(dirname "$0")/.." || exit 1
fails=0
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT

check() {
    if [ "$2" = "$3" ]; then
        echo "ok   $1"
    else
        echo "FAIL $1: got '$2' want '$3'"
        fails=$((fails + 1))
    fi
}

# Runs one launcher's filter on $tmp/conf in a clean environment (plus
# CPK_ZOOM=150, which the environment sets and the file must not override)
# and prints the names it exported, sorted, one line.
filtered() {
    sed -n '/# conf filter: begin/,/# conf filter: end/p' "$1" > "$tmp/block"
    [ -s "$tmp/block" ] || { echo "no filter block"; return; }
    env -i PATH="$PATH" CPK_ZOOM=150 CONF_FILE="$tmp/conf" dash -c '. "$1"; env' sh "$tmp/block" |
        sed -n 's/=.*//p' | grep -vE '^(PATH|PWD|OLDPWD|SHLVL|CONF_FILE|_)$' | sort | tr '\n' ' '
}

cat > "$tmp/conf" <<'EOF'
# a comment
CPK_ZOOM=200
CPK_FAST_WAVEFORM=DU
CPK_TOUCH_SWAP_XY=1
CPK_TOUCH_MIRROR_X=1
CPK_TOUCH_MIRROR_Y=1
CPK_DEBUG_TOUCH=1
CPK_KEEP_WIFI=1
CPK_POWER_LOG=0
CPK_PAGE_KEYS_SWAP=1
CPK_SUSPEND=1
CPK_COVER_LEVEL=1
CPK_COVER_INVERT=1
CPK_LIGHT_SYSFS=/sys/class/backlight/x
CPK_LIGHT_WARM_SYSFS=/sys/class/backlight/y
CROSSPOINT_SIM_SD=/
CPK_TOUCH_DEVICE=/dev/input/event9
CPK_START_TIMEOUT=10
CROSSPOINT_SIM_HTTP_PORT=8080
CPK_PAUSE_KINDLE_UI=0
CPK_NETWORK=1
CPK_KINDLE_MODE=koreader
CPK_POWERD_SLEEP=1
CPK_DATA_DIR=/
LD_PRELOAD=/mnt/us/evil.so
PATH=/mnt/us
CURL_CA_BUNDLE=/mnt/us/ca.pem
CPK_BARE=1
CPK_SUSPEND_CMD=/mnt/us/x
CPK_WIFI_CMD=/mnt/us/x
CPK_MAINT_CMD=/mnt/us/x
CPK_HALL_PATH=/x
CPK_POWER_DEVICE=/dev/input/event9
CPK_TEST_CRED_DIR=/mnt/us
CPK_TEST_SERVE_IDLE_MS=1
CPK_FAKE_FB=1
CPK_LOG=-
CROSSPOINT_SIM_HTTP_ROUTES=/x
CROSSPOINT_SIM_SCREEN_TEXT=1
CPK_UNKNOWN=1
bad name=1
EOF

shared="CPK_COVER_INVERT CPK_COVER_LEVEL CPK_DEBUG_TOUCH CPK_FAST_WAVEFORM CPK_KEEP_WIFI CPK_LIGHT_SYSFS CPK_LIGHT_WARM_SYSFS CPK_PAGE_KEYS_SWAP CPK_POWER_LOG CPK_SUSPEND CPK_TOUCH_MIRROR_X CPK_TOUCH_MIRROR_Y CPK_TOUCH_SWAP_XY"

# Bare system: the documented settings, never the storage root, the network
# switch, the input device or anything that runs or redirects as root.
check "bare: only documented settings" \
    "$(filtered kual/crosspoint/bin/crosspoint-bare.sh)" \
    "$(echo "$shared CPK_ZOOM" | tr ' ' '\n' | sort | tr '\n' ' ')"

# Framework: also its own launcher settings and the upstream ones.
check "framework: only documented settings" \
    "$(filtered kual/crosspoint/bin/crosspoint.sh)" \
    "$(echo "$shared CPK_ZOOM CROSSPOINT_SIM_SD CPK_TOUCH_DEVICE CPK_START_TIMEOUT CROSSPOINT_SIM_HTTP_PORT CPK_PAUSE_KINDLE_UI CPK_NETWORK CPK_KINDLE_MODE" | tr ' ' '\n' | sort | tr '\n' ' ')"

# The environment wins over the file.
zoom() {
    sed -n '/# conf filter: begin/,/# conf filter: end/p' "$1" > "$tmp/block"
    env -i PATH="$PATH" CPK_ZOOM=150 CONF_FILE="$tmp/conf" dash -c '. "$1"; echo "$CPK_ZOOM"' sh "$tmp/block"
}
check "bare: environment wins" "$(zoom kual/crosspoint/bin/crosspoint-bare.sh)" 150
check "framework: environment wins" "$(zoom kual/crosspoint/bin/crosspoint.sh)" 150

if [ "$fails" = 0 ]; then
    echo "all passed"
else
    echo "$fails failed"
    exit 1
fi
