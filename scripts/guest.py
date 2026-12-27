#!/usr/bin/env python3
"""Guest mode's daily phone message, via ntfy.sh. ui.c runs it at 21:00.

Sends counts only, to the topic in cat_cfg.txt (ntfy_topic=...). The topic
name is the only thing keeping it private, so make it long and random.
No message at all means the panel or the wifi is down.
"""
import collections, sys, time, urllib.request

from hue import cfg   # chdirs to the project root and reads cat_cfg.txt


def summary(lines, now):
    n = collections.Counter()
    for line in lines:
        when, _, what = line.strip().partition(',')
        if when.isdigit() and now - 86400 < int(when) <= now:
            n[what] += 1
    if not n:
        return 'No activity in the last 24 h.'
    return ('Last 24 h on the panel: lights %d, cleaning %d. '
            'Lights switched elsewhere: %d.' % (n['light'], n['clean'] + n['vacuum'], n['switch']))


def main():
    topic = cfg('ntfy_topic')
    if not topic:
        sys.exit('no ntfy_topic in cat_cfg.txt')
    try:
        with open('activity.csv') as f:
            lines = f.readlines()
    except OSError:
        lines = []
    req = urllib.request.Request('https://ntfy.sh/' + topic,
                                 data=summary(lines, time.time()).encode(),
                                 headers={'Title': 'Guest activity'})
    for attempt in range(6):          # the wifi drops; try for an hour
        try:
            urllib.request.urlopen(req, timeout=20).close()
            return print('sent')
        except OSError as e:
            print('ntfy:', e, file=sys.stderr, flush=True)
            if attempt < 5:
                time.sleep(600)
    sys.exit(1)


if __name__ == '__main__':
    if '--selftest' in sys.argv:
        assert summary([], 1000) == 'No activity in the last 24 h.'
        got = summary(['90000,light\n', '90001,clean', '90002,vacuum', '90003,switch', '1,light', 'junk'], 100000)
        assert got == 'Last 24 h on the panel: lights 1, cleaning 2. Lights switched elsewhere: 1.', got
        print('guest: ok')
    else:
        main()
