#!/usr/bin/env python3
"""Pair an 8BitDo (switch on S) through its USB cable, as a Switch dock does:
the controller hands over the Bluetooth key, so the radios never negotiate one.
Protocol: dekuNukem's notes, subcommand 0x01. With the cable plugged in:
  sudo python3 scripts/pair-usb.py        (`test` instead checks it, no hardware)"""
import configparser, fcntl, glob, os, select, shutil, struct, subprocess, sys, time

def tell(s): print("\n" + s, flush=True)
def run(*a, t=20):
    try: r = subprocess.run(a, capture_output=True, text=True, stdin=subprocess.DEVNULL, timeout=t); o = r.stdout + r.stderr
    except subprocess.TimeoutExpired: o = "(timed out)"
    return o

count = 0
def ask(fd, sub, data):
    """Send one subcommand; return its reply's payload, or None."""
    global count
    count = (count + 1) & 15
    msg = bytes([1, count]) + bytes.fromhex("0001404000014040") + bytes([sub]) + data
    os.write(fd, msg.ljust(64, b"\0"))
    end = time.time() + 2
    while time.time() < end:
        if not select.select([fd], [], [], .1)[0]: continue
        r = os.read(fd, 64)
        if len(r) > 15 and r[0] == 0x21 and r[14] == sub:
            return r[15:] if r[13] & 0x80 else None

def exchange(fd, host):
    """The three steps. host = the Pi's address, 'AA:BB:..'. Returns the link key."""
    wire = bytes.fromhex(host.replace(":", ""))[::-1]
    a = ask(fd, 1, b"\1" + wire)
    if not a or a[0] != 1: tell("Step 1 refused: %s" % (a and a[:8].hex())); return None
    b = ask(fd, 1, b"\2")
    if not b or b[0] != 2 or len(b) < 17: tell("Step 2 gave no key."); return None
    key = bytes(x ^ 0xAA for x in b[1:17])[::-1]
    if not ask(fd, 1, b"\3"): tell("Step 3: the controller did not save it."); return None
    return key

def stored_host(fd):
    """Read back who the controller says it is paired to (its flash, 0x2000)."""
    r = ask(fd, 0x10, struct.pack("<IB", 0x2000, 10))
    if r and len(r) >= 15 and r[5] == 0x95: return ":".join("%02X" % x for x in r[9:15])

def info_text(old, key):
    c = configparser.ConfigParser(interpolation=None); c.optionxform = str
    c.read_string(old)
    for s, kv in (("General", {"Name": "Pro Controller", "Class": "0x002508", "SupportedTechnologies": "BR/EDR;",
                               "Trusted": "true", "Blocked": "false"}),
                  ("DeviceID", {"Source": "2", "Vendor": "1406", "Product": "8201", "Version": "1"}),
                  ("LinkKey", {"Key": key.hex().upper(), "Type": "4", "PINLength": "0"})):
        if not c.has_section(s): c.add_section(s)
        c[s].update(kv)
    import io
    out = io.StringIO(); c.write(out, space_around_delimiters=False); return out.getvalue()

def usb_pad():
    for h in glob.glob("/sys/class/hidraw/hidraw*"):
        u = open(h + "/device/uevent").read()
        if "HID_ID=0003:0000057E:00002009" in u: return "/dev/" + os.path.basename(h)

def bt_event(mac):
    for d in glob.glob("/sys/class/input/event*"):
        try:
            n = open(d + "/device/name").read(); bus = open(d + "/device/id/bustype").read()
            ff = open(d + "/device/capabilities/ff").read().split()
            uniq = open(d + "/device/uniq").read().strip().upper()
        except OSError: continue
        if bus.strip() == "0005" and uniq == mac and "Pro Controller" in n and "IMU" not in n and any(int(x, 16) for x in ff):
            return "/dev/input/" + os.path.basename(d)

def shake(dev):
    fd = os.open(dev, os.O_RDWR)
    fx = bytearray(struct.pack("=HhHHHHHxxHH", 0x50, -1, 0, 0, 0, 700, 0, 0xFFFF, 0xFFFF).ljust(44, b"\0"))
    fcntl.ioctl(fd, 0x402C4580, fx); i = struct.unpack_from("=h", fx, 2)[0]
    for _ in range(3): os.write(fd, struct.pack("=IIHHi", 0, 0, 0x15, i, 1)); time.sleep(1.2)
    os.close(fd)

def wait(seconds, mac):
    end = time.time() + seconds
    while time.time() < end:
        d = bt_event(mac)
        if d: return d
        time.sleep(.5)

def main():
    if os.geteuid(): sys.exit("Run it with sudo.")
    raw = usb_pad()
    if not raw: sys.exit("No controller in S mode on the cable. Plug it in and run me again.")
    host = open("/sys/class/bluetooth/hci0/address").read().strip().upper() if os.path.exists("/sys/class/bluetooth/hci0/address") else run("bluetoothctl", "list").split()[1]
    fd = os.open(raw, os.O_RDWR)
    mac = ask(fd, 2, b"")
    if not mac: sys.exit("The controller does not answer over the cable.")
    mac = ":".join("%02X" % x for x in mac[4:10])
    tell("Controller %s. Asking it for a key..." % mac)
    key = exchange(fd, host)
    if not key: sys.exit("It does not support pairing by cable.")
    tell("Got the key. The controller says it is paired to: %s" % (stored_host(fd) or "(cannot read)"))
    os.close(fd)

    d = "/var/lib/bluetooth/%s/%s" % (host, mac)
    while run("pgrep", "-f", "pair-pads.sh").strip(): time.sleep(3)
    run("systemctl", "stop", "bluetooth")
    try:
        os.makedirs(d, mode=0o700, exist_ok=True)
        old = ""
        if os.path.exists(d + "/info"): shutil.copy2(d + "/info", d + "/info.bak"); old = open(d + "/info").read()
        with open(os.open(d + "/info", os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600), "w") as f: f.write(info_text(old, key))
    finally:
        run("systemctl", "start", "bluetooth")
    time.sleep(3)

    tell(">>> UNPLUG the cable, wait 3 seconds, then press HOME once.")
    dev = wait(40, mac)
    if not dev:
        tell(">>> Not yet. Hold the PAIR button for 3 seconds (switch on S).")
        time.sleep(5)
        for _ in range(4):
            run("bluetoothctl", "connect", mac, t=15)
            dev = wait(5, mac)
            if dev: break
    if dev:
        time.sleep(2); tell("CONNECTED over Bluetooth. It should shake three times..."); shake(dev)
    else:
        tell("No Bluetooth connection.")

def test():
    import socket
    host, key = "B8:27:EB:05:10:B1", bytes(range(16))
    a, b = socket.socketpair(socket.AF_UNIX, socket.SOCK_DGRAM)
    def reply(sub, payload): b.send((bytes([0x21] + [0] * 12 + [0x81, sub]) + payload).ljust(64, b"\0"))
    reply(1, b"\1" + bytes(6)); b.send(bytes([0x30]) + bytes(63))       # input reports are skipped
    reply(1, b"\2" + bytes(x ^ 0xAA for x in key[::-1])); reply(1, b"\3")
    assert exchange(a.fileno(), host) == key
    sent = b.recv(64)
    assert sent[0] == 1 and sent[10:18] == bytes.fromhex("0101b11005eb27b8"), sent.hex()
    b.recv(64); b.recv(64)
    reply(0x10, struct.pack("<IB", 0x2000, 10) + bytes([0x95, 0x22, 0, 0]) + bytes.fromhex(host.replace(":", "")))
    assert stored_host(a.fileno()) == host
    t = info_text("[General]\nName=old\n", key)
    assert "Name=Pro Controller" in t and "Key=000102030405060708090A0B0C0D0E0F" in t and "Type=4" in t
    print("ok")

if __name__ == "__main__": test() if "test" in sys.argv[1:] else main()
