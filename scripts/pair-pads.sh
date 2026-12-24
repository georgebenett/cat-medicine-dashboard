#!/bin/bash
# Pair 8BitDo controllers. The Games screen runs this; it also works by hand:
#   scripts/pair-pads.sh [seconds]
# Put the pad in pairing mode first (hold its pair button for 3 seconds).
# Afterwards a paired pad reconnects by itself when its Home button is pressed.
exec 9<"$0"; flock -n 9 || exit 0          # one at a time
secs=${1:-60}
{ echo "scan on"; sleep "$secs"; } | bluetoothctl > /dev/null &
while ((SECONDS < secs)); do
    while read -r _ mac name; do
        info=$(bluetoothctl info "$mac" < /dev/null)
        # RSSI: heard in this scan, so it is in pairing mode right now.
        [[ $info == *"RSSI:"* && $info != *"Connected: yes"* ]] || continue
        echo "pairing $name ($mac)"
        # Paired already but asking again: it has forgotten us, so start over.
        if [[ $info == *"Paired: yes"* ]]; then
            bluetoothctl remove "$mac" < /dev/null > /dev/null; continue
        fi
        bluetoothctl --agent NoInputNoOutput --timeout 15 pair "$mac" < /dev/null | tail -1
        bluetoothctl trust "$mac" < /dev/null > /dev/null
        bluetoothctl --timeout 10 connect "$mac" < /dev/null | tail -1
    done < <(bluetoothctl devices < /dev/null | grep -iE '8BitDo|Pro Controller')
    sleep 2
done
wait
