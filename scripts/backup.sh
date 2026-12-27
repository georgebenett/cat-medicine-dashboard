#!/bin/bash
# Copy the log and the leaderboard off this SD card and into a private git repo.
#
# The Pi already authenticates to github as georgebenett over ssh, so this
# needs no new credentials, no daemon and no cloud dependency. git also
# gives point-in-time restore for free: every backup is a commit, so a log
# corrupted by a bad shutdown can be recovered from the commit before it.
#
# Run by cat-backup.timer, hourly. Safe to run by hand.
set -e
cd "$(dirname "$0")/.."   # scripts/ -> project root

REPO="${CAT_BACKUP_REPO:-$HOME/cat_backup}"
if [ ! -d "$REPO/.git" ]; then
    echo "no backup clone at $REPO - see 'Backing up the log' in README.md" >&2
    exit 1
fi

# Back up whatever exists. A missing log is not an error - it just means
# nothing has been logged yet, or it was reset.
copied=0
[ -f cat_log.csv ] && { cp -f cat_log.csv "$REPO/cat_log.csv"; copied=1; }
# The games leaderboard, which has guests' names in it: private repo only.
[ -f scores.csv ] && { cp -f scores.csv "$REPO/scores.csv"; copied=1; }
# What guests did in guest mode, one line per tap or switch.
[ -f activity.csv ] && { cp -f activity.csv "$REPO/activity.csv"; copied=1; }
# Device names that joined the Wi-Fi, without their hardware addresses.
[ -f wifi_known.txt ] && { cut -d, -f2- wifi_known.txt > "$REPO/wifi_devices.csv"; copied=1; }
# Redact the API key: the config is worth backing up, the credential is
# not, and this repo is a remote we do not want secrets ending up in.
[ -f cat_cfg.txt ] && {
    sed -e 's/^transit_key=.*/transit_key=<redacted>/' \
        -e 's/^hue_key=.*/hue_key=<redacted>/' \
        -e 's/^ntfy_topic=.*/ntfy_topic=<redacted>/' cat_cfg.txt > "$REPO/cat_cfg.txt"
    copied=1
}
# Archives from a Reset, so a mis-tap is recoverable from the backup too.
for a in archive_*.csv; do
    [ -e "$a" ] && { cp -f "$a" "$REPO/"; copied=1; }
done
[ "$copied" = 1 ] || { echo "nothing to back up yet"; exit 0; }

cd "$REPO"
git add -A
# --quiet exits 0 when there is nothing staged, so this is the "unchanged" path.
if git diff --cached --quiet; then
    echo "unchanged"
    exit 0
fi

n=$(grep -c . cat_log.csv 2>/dev/null || true); n=${n:-0}
plural=s; [ "$n" = 1 ] && plural=
git commit -q -m "$(date '+%Y-%m-%d %H:%M') - $n event$plural"

# Don't let a wifi drop fail the unit: the next run picks it up, and the
# commit is already safely on disk.
if git push -q origin main 2>/dev/null; then
    echo "pushed ($n event$plural)"
else
    echo "committed locally, push failed - will retry next run" >&2
fi
