#!/usr/bin/env python3
"""Guest mode's phone messages, via ntfy.sh. ui.c runs both:

  guest.py          at 21:00, the last 24 h. No message at all means the
                    panel or the wifi is down.
  guest.py --wifi   every 5 minutes, names any device not seen before

They go to the topic in cat_cfg.txt (ntfy_topic=...). The topic name is the
only thing keeping them private, so make it long and random.

Devices are whoever answers a ping on the LAN, named by the router's DNS, so
no router password. wifi_known.txt is "mac,first seen,name"; the first run
records what is already there as known (first seen 0) and says nothing.
"""
import collections, os, socket, subprocess, sys, time, urllib.request

from hue import cfg   # chdirs to the project root and reads cat_cfg.txt


KNOWN = 'wifi_known.txt'


def known():
    try:
        with open(KNOWN) as f:
            return [l.rstrip('\n').split(',', 2) for l in f if l.count(',') >= 2]
    except OSError:
        return []


def neighbours(text):
    """{mac: ip} from `ip -4 neigh`. FAILED entries have no lladdr."""
    out = {}
    for line in text.splitlines():
        p = line.split()
        if 'lladdr' in p:
            out[p[p.index('lladdr') + 1]] = p[0]
    return out


def scan():
    gw = subprocess.check_output(['ip', 'route', 'show', 'default'], text=True).split()[2]
    net = gw.rsplit('.', 1)[0]                  # ponytail: assumes a /24, as home routers are
    pings = [subprocess.Popen(['ping', '-c1', '-W2', '%s.%d' % (net, i)],
                              stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
             for i in range(1, 255)]
    for p in pings:
        p.wait()
    found = neighbours(subprocess.check_output(['ip', '-4', 'neigh', 'show'], text=True))
    return {mac: ip for mac, ip in found.items() if ip.startswith(net + '.')}


def name_of(ip):
    try:
        name = socket.gethostbyaddr(ip)[0].replace(',', ' ').strip('. ')
    except OSError:
        name = ''
    return name or 'unnamed device'          # the router calls some '.'


def wifi():
    old, found = known(), scan()
    seen = {row[0] for row in old}
    first = not os.path.exists(KNOWN)
    when = 0 if first else int(time.time())
    new = [[mac, str(when), name_of(ip)] for mac, ip in found.items() if mac not in seen]
    if not new:
        return
    # Unsent devices stay unrecorded, so the next run tries again.
    if not first and not send('New on the Wi-Fi: ' + ', '.join(r[2] for r in new)):
        sys.exit(1)
    with open(KNOWN + '.tmp', 'w') as f:
        f.writelines(','.join(r) + '\n' for r in old + new)
    os.replace(KNOWN + '.tmp', KNOWN)          # works whoever owns the old one
    if first:
        print('%d devices recorded as already known' % len(new))


def send(text):
    topic = cfg('ntfy_topic')
    if not topic:
        sys.exit('no ntfy_topic in cat_cfg.txt')
    req = urllib.request.Request('https://ntfy.sh/' + topic, data=text.encode(),
                                 headers={'Title': 'Guest activity'})
    try:
        urllib.request.urlopen(req, timeout=20).close()
    except OSError as e:
        print('ntfy:', e, file=sys.stderr, flush=True)
        return False
    print('sent:', text)
    return True


def summary(lines, devices, now):
    n = collections.Counter()
    for line in lines:
        when, _, what = line.strip().partition(',')
        if when.isdigit() and now - 86400 < int(when) <= now:
            n[what] += 1
    names = [name for _, when, name in devices if now - 86400 < int(when) <= now]
    out = []
    if n:
        out.append('Last 24 h on the panel: lights %d, cleaning %d. Lights switched elsewhere: %d.'
                   % (n['light'], n['clean'] + n['vacuum'], n['switch']))
    if names:
        out.append('New on the Wi-Fi: %s.' % ', '.join(names))
    return ' '.join(out) or 'No activity in the last 24 h.'


def main():
    try:
        with open('activity.csv') as f:
            lines = f.readlines()
    except OSError:
        lines = []
    text = summary(lines, known(), time.time())
    for attempt in range(6):          # the wifi drops; try for an hour
        if send(text):
            return
        if attempt < 5:
            time.sleep(600)
    sys.exit(1)


if __name__ == '__main__':
    if '--selftest' in sys.argv:
        assert summary([], [['aa', '0', 'mine']], 100000) == 'No activity in the last 24 h.'
        got = summary(['90000,light\n', '90001,clean', '90002,vacuum', '90003,switch', '1,light', 'junk'],
                      [['aa', '0', 'mine'], ['bb', '90000', 'Annas-iPhone']], 100000)
        assert got == ('Last 24 h on the panel: lights 1, cleaning 2. Lights switched elsewhere: 1. '
                       'New on the Wi-Fi: Annas-iPhone.'), got
        assert neighbours('1.2.3.4 dev wlan0 lladdr aa:bb STALE\n1.2.3.5 dev wlan0 FAILED') == {'aa:bb': '1.2.3.4'}
        print('guest: ok')
    elif '--wifi' in sys.argv:
        wifi()
    else:
        main()
