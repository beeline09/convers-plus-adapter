# usage: diff_traces.py <trace a> <trace b> [<tolerance us>]
#
# Puts traces of two builds of one firmware side by side, for a change that must not show on the buses:
# every frame with its moment (equal when they differ by less than the tolerance, 0 without it),
# the state at the checkpoints (without lastPing, which is the moment of the last command), and the whole
# text that went to the host.
import re
import sys

# A message with its "\r\n\r\n" runs over several lines of the trace file: a record is told from
# the continuation of the one before by its head - the moment, the kind and a space at a line start
RECORD = re.compile(rb"(?m)^(\d+) ([A-Za-z]+) (.*?)(?=^\d+ [A-Za-z]+ |\Z)", re.S)


def records(data):
    for match in RECORD.finditer(data):
        body = match.group(3)
        if match.group(2) in (b"usbout", b"uout") and body.endswith(b"\n"):
            body = body[:-1]        # the newline the trace adds after the record
        yield int(match.group(1)), match.group(2), body


def load(path):
    frames, states, usb, uart = [], [], b"", b""
    for moment, kind, body in records(open(path, "rb").read()):
        if kind in (b"ctx", b"crx", b"cdrop"):
            frames.append((moment, kind + b" " + body.rstrip(b"\r\n")))
        elif kind == b"state":
            label, fields = body.rstrip(b"\r\n").split(b" ", 1)
            states.append(label + b"|" + fields.rsplit(b" lastPing=", 1)[0])
        elif kind == b"usbout":
            usb += body
        elif kind == b"uout":
            uart += body.split(b" ", 1)[1]
    return {"frames": frames, "states": states, "usb": usb, "uart": uart}


def same_frames(a, b, tolerance_us=0):
    """True when the same frames went in the same order; the moments may differ by the tolerance."""
    if len(a) != len(b):
        return False
    for (ta, fa), (tb, fb) in zip(a, b):
        if fa != fb or abs(ta - tb) > tolerance_us:
            return False
    return True


def normalize(text):
    return re.sub(rb'"Uptime":\d+', b"", text)


if __name__ == "__main__":
    a = load(sys.argv[1])
    b = load(sys.argv[2])
    tolerance = int(sys.argv[3]) if len(sys.argv) > 3 else 0
    print("frames     ", "identical" if same_frames(a["frames"], b["frames"], tolerance) else "DIFFER: %d against %d" % (len(a["frames"]), len(b["frames"])))
    print("states     ", "identical" if a["states"] == b["states"] else "DIFFER")
    print("USB text   ", "identical" if normalize(a["usb"]) == normalize(b["usb"]) else "DIFFER")
    print("UART2 text ", "identical" if normalize(a["uart"]) == normalize(b["uart"]) else "DIFFER")
    if a["states"] != b["states"]:
        for x, y in zip(a["states"], b["states"]):
            if x != y:
                print("   a:", x.decode("utf-8", "replace")[:300])
                print("   b:", y.decode("utf-8", "replace")[:300])
    if not same_frames(a["frames"], b["frames"], tolerance):
        shown = 0
        for i, (x, y) in enumerate(zip(a["frames"], b["frames"])):
            if x != y:
                print("   first difference at frame %d:\n      a: %s\n      b: %s" % (i, x, y))
                shown += 1
                break
        extra = a["frames"][len(b["frames"]):] or b["frames"][len(a["frames"]):]
        if extra:
            print("   only in %s: %s" % ("a" if len(a["frames"]) > len(b["frames"]) else "b", extra[:4]))
    if normalize(a["usb"]) != normalize(b["usb"]):
        print("   a:", normalize(a["usb"])[:240])
        print("   b:", normalize(b["usb"])[:240])
