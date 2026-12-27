#!/usr/bin/env python3
"""Roborock control for the panel. Same hand-off as hue.py:

  roborock.txt   state, rewritten every few seconds   (UI reads)
  roborock.cmd   commands, one per line, consumed      (UI writes)

    clean <segment ids, comma separated|all> <passes 1-3> <both|vac|mop> <quiet|balanced|turbo|max>
                          stop whatever it is doing, then clean
    stop                  stop where it is
    dock                  stop, then go home

Needs python-roborock in a venv (see README) and one `roborock login`, which
caches the account in ~/.roborock. Control is over the LAN, with the cloud as
the library's own fallback. Rooms come from cat_cfg.txt:

    roborock_rooms=Kitchen:17,Bedroom:20,Bathroom:23,Living room:22,...

Segment ids come from `roborock home --device_id ...`.
"""
import asyncio, os, sys, time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from hue import cfg   # chdirs to the project root and reads cat_cfg.txt

from roborock.cli import RoborockContext, DeviceConnectionManager

ROOMS = [r.rsplit(':', 1) for r in cfg(
    'roborock_rooms', 'Kitchen:17,Bedroom:20,Bathroom:23,Living room:22,'
    'Guest bedroom:21,Balcony:16,Default:19').split(',')]
STATE, CMD = 'roborock.txt', 'roborock.cmd'
EVERY = 5.0
FAN = {'quiet': 101, 'balanced': 102, 'turbo': 103, 'max': 104}
FAN_OFF, WATER_OFF = 105, 200
# Water level for the mopping modes. These are the robot's own settings, so
# "vacuum only" leaves water off until something sets it again - hence we
# always set both.
WATER_ON = int(cfg('roborock_water', '203'))


def word(st):
    """One word for the panel. Anything unexpected shows the library's own name."""
    if st.error_code and st.error_code.value: return 'Error'
    if st.in_returning: return 'Returning'
    if st.in_cleaning and st.in_cleaning.value: return 'Cleaning'
    if st.state.value in (8, 100): return 'Docked'
    return st.state.name.replace('_', ' ').capitalize()


def write(st):
    tmp = STATE + '.tmp'
    with open(tmp, 'w') as f:
        f.write('updated=%d\nstatus=%s|%d\n' % (time.time(), word(st), st.battery or 0))
        for name, seg in ROOMS:
            f.write('room=%s|%s\n' % (name, seg))
    os.replace(tmp, STATE)           # the UI never sees half a file


def take_commands():
    try:
        with open(CMD) as f:
            lines = f.read().split('\n')
        os.remove(CMD)
    except OSError:
        return []
    return [l.split() for l in lines if l.strip()]


async def do(command, c):
    if c[0] not in ('clean', 'dock', 'stop'):
        return
    if c[0] == 'clean':              # parse first: a bad line must not stop a running job
        target, passes, mode, fan = c[1], min(max(int(c[2]), 1), 3), c[3], FAN[c[4]]
        segs = [int(seg) for _, seg in ROOMS] if target == 'all' else [int(s) for s in target.split(',')]
    await command.send('app_stop')
    if c[0] == 'stop':
        return
    await asyncio.sleep(2)
    if c[0] == 'dock':
        await command.send('app_charge')
        return
    await command.send('set_custom_mode', [FAN_OFF if mode == 'mop' else fan])
    await command.send('set_water_box_custom_mode', [WATER_OFF if mode == 'vac' else WATER_ON])
    if target == 'all' and passes == 1:
        await command.send('app_start')      # the whole map, named rooms or not
    else:
        await command.send('app_segment_clean', [{'segments': segs, 'repeat': passes}])


async def run(dev):
    st, command = dev.v1_properties.status, dev.v1_properties.command
    last = 0.0
    while True:
        for c in take_commands():
            await do(command, c)
            last = 0.0               # show the result without waiting a poll
            await asyncio.sleep(1)
        if time.time() - last >= EVERY:
            await st.refresh()
            write(st)
            last = time.time()
        await asyncio.sleep(0.3)


async def main():
    while True:                      # wifi and the cloud both drop; just try again
        mgr = DeviceConnectionManager(RoborockContext())
        try:
            await mgr.ensure_device_manager()
            dev = next(iter(mgr._devices.values()))
            await run(dev)
        except Exception as e:
            print('roborock:', repr(e), file=sys.stderr, flush=True)
        finally:
            await mgr.close()
        await asyncio.sleep(30)


if __name__ == '__main__':
    asyncio.run(main())
