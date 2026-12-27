#!/bin/bash
# Find, pair and connect a Bluetooth speaker. The Speaker page of the Games
# screen runs this and talks to it through two files, as with the lights:
#   speaker.txt   out: "search", "busy MAC", "failed MAC", "idle" or "missing",
#                 then one line per speaker: MAC new|paired|connected NAME
#   speaker.cmd   in:  "connect MAC", "disconnect MAC" or "stop"
# By hand: scripts/speaker.sh [seconds]
cd "$(dirname "$0")/.." || exit 1
exec 9<"scripts/speaker.sh"; flock -w 5 9 || exit 0      # one at a time
secs=${1:-60}
bt() { timeout 25 bluetoothctl "$@" < /dev/null 2>&1; }

# Speakers and headphones, not TVs (class ..043c): those would only get a
# pairing request on their screen.
list() {
    local mac name info state
    bt devices | while read -r _ mac name; do
        [ -e speaker.cmd ] && break
        info=$(bt info "$mac")
        [[ $info == *"Icon: audio"* && ! $info =~ Class:\ 0x[0-9a-f]{4}043c ]] || continue
        if   [[ $info == *"Connected: yes"* ]]; then state=connected
        elif [[ $info == *"Paired: yes"* ]];    then state=paired
        elif [[ $info == *"RSSI:"* ]];          then state=new
        else continue; fi
        echo "$mac $state $name"
    done
}
status() { say=$1; { echo "$say"; echo "$found"; } > speaker.tmp && mv speaker.tmp speaker.txt; }

found=
if ! command -v bluealsa > /dev/null; then status missing; exit 1; fi

# One bluetoothctl held open: the search ends when it does.
exec 8> >(exec bluetoothctl > /dev/null 2>&1 9<&-)
trap 'echo "scan off" >&8; sleep 0.3; exec 8>&-; rm -f speaker.cmd' EXIT
search() { echo "scan bredr" >&8; status search; }

connect() {
    local mac=$1 out
    status "busy $mac"
    echo "scan off" >&8; sleep 1                         # pairing while searching often fails
    out=$(bt info "$mac")
    [[ $out == *"not available"* ]] && return 1          # gone since it was listed; pair would wait for it
    if [[ $out != *"Paired: yes"* ]]; then
        bt --agent NoInputNoOutput --timeout 20 pair "$mac" | tail -1
        bt trust "$mac" > /dev/null                      # so it may reconnect by itself
    fi
    out=$(bt --timeout 15 connect "$mac"); echo "$out" | tail -1
    [[ $(bt info "$mac") == *"Connected: yes"* && $out != *"Failed"* ]] && return 0
    # It has forgotten us: so do we, and the next try pairs afresh.
    [[ $out =~ key-missing|refused|[Aa]uthentication ]] && bt remove "$mac" > /dev/null
    return 1
}

search
end=$((SECONDS + secs))
while ((SECONDS < end)); do
    if [ -e speaker.cmd ]; then
        read -r verb mac < speaker.cmd; rm -f speaker.cmd
        [[ $verb == stop ]] && break
        [[ $mac =~ ^([0-9A-F]{2}:){5}[0-9A-F]{2}$ ]] || continue
        end=$((SECONDS + secs))
        if [[ $verb == connect ]]; then
            if connect "$mac"; then found=$(list); break; fi
            search; found=$(list); status "failed $mac"
        elif [[ $verb == disconnect ]]; then
            bt disconnect "$mac" > /dev/null; found=$(list); status search
        fi
        continue
    fi
    now=$(list)
    [ -e speaker.cmd ] && continue                       # cut short: keep the full list
    found=$now
    status "$say"
    sleep 1
done
status idle
