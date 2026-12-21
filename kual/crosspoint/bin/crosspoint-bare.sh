#!/bin/sh
# Launch CrossPoint Reader on a Kindle with no Amazon userspace: a bare Linux
# (e.g. an Alpine chroot on the Oasis 3) with /dev, /proc and /sys from the
# host. Unlike crosspoint.sh this pauses nothing, calls no lipc, eips or
# iptables, and restores nothing: there is no Kindle UI to give back.
#
# Run it from a shell, in the foreground:  sh crosspoint-bare.sh
# Settings > System > Restart starts CrossPoint again (same process). Leave it with
# Settings > System > Maintenance > "Boot stock Kindle" (exit status 10,
# passed on as this script's own: the caller decides what to boot) or Ctrl-C.
# With CPK_USB_TRANSFER=1, Home > "USB transfer" exits with status 12, also
# passed on as this script's own.
# With no Amazon power daemon, CrossPoint itself powers the Kindle off when
# the battery is empty (below 4% or at most 3460 mV, no charger); if that
# power-off fails it exits with status 10 too.
#
# Settings: environment variables, or NAME=value lines in crosspoint.conf
# next to bin/ (the variables below; see crosspoint.conf for the rest).
# CPK_NETWORK, CPK_SUSPEND_CMD, CPK_MAINT_CMD, CPK_WIFI_CMD, CPK_USB_TRANSFER, CPK_COVER_GPIO,
# CPK_COVER_GPIO_CLOSED, CPK_AUTO_FLIP, the test hooks (CPK_TEST_*, among
# them CPK_TEST_POWEROFF, which replaces the empty-battery power-off), and
# CPK_COVER_KEEP, CPK_AUTO_FLIP_STATE and CPK_BATTERY_WARNED (internal:
# passed from CrossPoint to itself across its restarts) are only taken from
# the environment.
#   CROSSPOINT_SIM_SD  folder CrossPoint treats as its SD card (default /mnt/us)
#   CPK_DATA_DIR       settings, caches and crosspoint.log (default /mnt/us/crosspoint)
#   CPK_NETWORK        1 allows file transfer, OPDS, sync and every network
#                      request; default 0 (off). The file transfer server has
#                      no password and serves the whole SD folder.
#   CPK_PAGE_KEYS_SWAP 1 = the page-turn buttons the other way round
#   CPK_SUSPEND_CMD    absolute path of a root-owned program that takes Wi-Fi
#                      down, suspends (echo mem > /sys/power/state), brings
#                      Wi-Fi back and exits 0 after the wake. CrossPoint runs
#                      it, without a shell or arguments, for each sleep; on
#                      any other exit it keeps the sleep screen up instead.
#                      Unset (default): see CPK_SUSPEND.
#   CPK_MAINT_CMD      absolute path of a root-owned helper that turns Wi-Fi
#                      and an SSH server on and off (Settings > System >
#                      Maintenance > "Maintenance access"). CrossPoint runs it
#                      without a shell as `<cmd> on|off|status` and turns it
#                      off before every sleep, restart and exit. Unset: this
#                      script sets it to bin/maint.sh when that file is a
#                      regular file owned by root, executable and writable by
#                      no one else (never true on the FAT drive); CrossPoint
#                      checks the same before every run. Unset and no
#                      trusted bin/maint.sh: the row is not shown.
#   CPK_WIFI_CMD       absolute path of a root-owned helper that lists, scans,
#                      adds and forgets the Wi-Fi networks Maintenance access
#                      may join (Settings > System > Maintenance > "Wi-Fi
#                      networks"). CrossPoint runs it without a shell as
#                      `<cmd> list|scan|add|forget`; a password goes to its
#                      stdin only. Unset: this script sets it to bin/wifi.sh
#                      under the same rule as bin/maint.sh above. Unset and
#                      no trusted bin/wifi.sh: the row is not shown. It does
#                      not turn on CPK_NETWORK.
#   CPK_USB_TRANSFER   1 = Home shows "USB transfer" (its last row): after a
#                      confirmation CrossPoint draws a last screen and exits
#                      with status 12. The caller handles that status by
#                      offering the storage over USB and restarting the
#                      Kindle when the computer ejects it; CrossPoint does
#                      nothing with USB itself. Anything but 1 = not shown.
#   CPK_SUSPEND        1 = sleep writes "mem" to /sys/power/state itself
#                      (Wi-Fi must already be down); default 0: the sleep
#                      screen stays up, the CPU idles
#   CPK_COVER_GPIO     Oasis 3: the hall sensor's GPIO line, read as the
#                      cover (default 54; CrossPoint exports it if needed),
#                      or off = use the cover switch input device instead
#   CPK_COVER_GPIO_CLOSED  the line level that means closed (default 1)
#   CPK_AUTO_FLIP      Oasis 3: 1 (default) = turning the Kindle round for the
#                      other hand turns the screen, the touch and the page
#                      buttons by 180 degrees (bma2x2 accelerometer); 0 = off.
#                      The last state is kept in .kindle-flip in CPK_DATA_DIR
#   CPK_COVER_LEVEL    cover switch input device (CPK_COVER_GPIO=off or not
#                      an Oasis 3): 1 = act on its reported state; default:
#                      every change is a move (close when awake, open when
#                      asleep), as the Oasis 3's state goes stale in suspend
#   CPK_COVER_INVERT   1 = the cover switch reads the other way round (with
#                      CPK_COVER_LEVEL=1 only)
#   CPK_LIGHT_SYSFS    white (brightness) backlight folders, ':'-separated;
#                      default max77796-bl on the Oasis 3, else the first
#                      /sys/class/backlight entry
#   CPK_LIGHT_WARM_SYSFS amber (warmth) folders; default lm3697-bl1 on the
#                      Oasis 3, else none. Both light settings may come from
#                      crosspoint.conf: CrossPoint only accepts
#                      /sys/class/backlight/<name> folders with brightness
#                      and max_brightness, and only writes brightness.
#   CPK_LOG            - = log to this terminal instead of crosspoint.log

BIN_DIR="$(cd "$(dirname "$0")" && pwd)"
BIN="$BIN_DIR/crosspoint"
CONF="$BIN_DIR/../crosspoint.conf"

# Optional settings: CPK_* and CROSSPOINT_* NAME=value lines only (the file
# may sit on the shared drive: nothing else, such as PATH, is taken from it).
# The environment wins.
if [ -f "$CONF" ]; then
    while IFS= read -r line; do
        name="${line%%=*}"
        case "$line" in *=*) ;; *) continue ;; esac
        case "$name" in
            *[!A-Za-z0-9_]*) continue ;;
            # Not from a file: turning the network on, the test hooks that
            # redirect writes, the suspend program (run as root) and the
            # cover's GPIO line (exported as root), the maintenance and
            # Wi-Fi networks helpers (run as root), the USB transfer entry
            # and the auto flip take a deliberate environment variable. The
            # screen text log would put network names and a shown password
            # in crosspoint.log.
            CPK_NETWORK|CPK_BARE|CPK_TEST_*|CPK_FAKE_*|CPK_POWER_STATE_PATH|CPK_SUSPEND_CMD|CPK_MAINT_CMD|CPK_WIFI_CMD|CROSSPOINT_SIM_SCREEN_TEXT|CPK_USB_TRANSFER|CPK_COVER_KEEP|CPK_COVER_GPIO|CPK_COVER_GPIO_CLOSED|CPK_AUTO_FLIP|CPK_AUTO_FLIP_STATE|CPK_BATTERY_WARNED) continue ;;
            CPK_*|CROSSPOINT_*) ;;
            *) continue ;;
        esac
        eval "[ -n \"\${$name+set}\" ]" || export "$line"
    done < "$CONF"
fi

# Maintenance access helper: by default bin/maint.sh, but only if it is as
# trusted as this script's own install (a root-owned file nobody else can
# write; on the FAT drive every file reads -rwxrwxrwx, so never there).
# Same rule as kindle_maint::trusted() in src/KindleMaint.h.
maint_trusted() {
    case "$1" in /*) ;; *) return 1 ;; esac
    [ -f "$1" ] && [ ! -L "$1" ] || return 1
    # shellcheck disable=SC2046
    set -f; set -- $(ls -ln "$1" 2>/dev/null); set +f
    [ "$3" = 0 ] || return 1
    case "$1" in
        -[r-][w-]x[r-]-[x-][r-]-[x-] | -[r-][w-]x[r-]-[x-][r-]-[x-][.+]) return 0 ;;
    esac
    return 1
}
if [ -z "${CPK_MAINT_CMD:-}" ] && maint_trusted "$BIN_DIR/maint.sh"; then
    export CPK_MAINT_CMD="$BIN_DIR/maint.sh"
fi
# Wi-Fi networks helper: bin/wifi.sh under the same rule.
if [ -z "${CPK_WIFI_CMD:-}" ] && maint_trusted "$BIN_DIR/wifi.sh"; then
    export CPK_WIFI_CMD="$BIN_DIR/wifi.sh"
fi

export CPK_BARE=1
export CPK_NETWORK="${CPK_NETWORK:-0}"
export CROSSPOINT_SIM_SD="${CROSSPOINT_SIM_SD:-/mnt/us}"
DATA_DIR="${CPK_DATA_DIR:-/mnt/us/crosspoint}"
LOG="$DATA_DIR/crosspoint.log"

mkdir -p "$DATA_DIR" || exit 1
cd "$DATA_DIR" || exit 1
if [ "${CPK_LOG:-}" != "-" ]; then
    [ -f "$LOG" ] && mv -f "$LOG" "$LOG.old"
    echo "CrossPoint log: $LOG"
    exec >"$LOG" 2>&1
fi
echo "== CrossPoint for Kindle (bare system), $(date)"
cat /proc/version 2>/dev/null

[ -x "$BIN" ] || chmod +x "$BIN" 2>/dev/null
"$BIN"
STATUS=$?
case "$STATUS" in
    0) echo "CrossPoint exited normally" ;;
    3) echo "CrossPoint could not open the screen (/dev/fb0)" ;;
    4) echo "CrossPoint found no touchscreen (set CPK_TOUCH_DEVICE)" ;;
    10) echo "CrossPoint asked to boot the stock Kindle, or its empty-battery power-off failed (exit status 10)" ;;
    12) echo "CrossPoint asked for a USB transfer (exit status 12)" ;;
    *) echo "CrossPoint exited with status $STATUS" ;;
esac
exit "$STATUS"
