#!/usr/bin/env python3
# What code of the frequency each firmware puts on the bus (the 0x2D5 frame of the radio job): every
# 50 kHz step of 76.00..82.00 MHz, some values above, then medium wave. Writes scripts/bands.txt, runs the
# original firmware and the project's one on it, and compares what they sent.
# usage: frequency_codes.py <project directory of the firmware>
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
PROJECT = os.path.abspath(sys.argv[1])
HOLD, FIRST = 3300, 1500         # ms: a value is held three and a third seconds, the job sends once a second
SETTLE = 1100                    # a frame that leaves less than this after the command may still carry the old value
fm100 = [7600 + 5 * i for i in range(121)] + [8750, 9010, 10110, 10135, 10490, 10765, 10800]
mw_khz = [153, 531, 999, 1400, 1530, 1620]


def text(f100):
    """the way the app writes a frequency: as few decimals as needed, at most two"""
    if f100 % 100 == 0:
        return "%d" % (f100 // 100)
    if f100 % 10 == 0:
        return "%d.%d" % (f100 // 100, f100 % 100 // 10)
    return "%d.%02d" % (f100 // 100, f100 % 100)


def scenario():
    lines = ["# every 50 kHz step of 76.00..82.00 MHz, some values above, then medium wave, each held for %d ms:" % HOLD,
             "# the radio job sends the frequency once a second, so a value has to be held to be seen on the bus.",
             "# tools/frequency_codes.py writes this file and reads the traces", "200 usb M1"]
    moments, t = {}, 300
    for _ in range(3):            # the original firmware loses commands that come close behind each other
        lines.append("%d usb RM3" % t)
        t += 300
    t = FIRST
    for f in fm100:
        lines.append("%d usb RFF%s" % (t, text(f)))
        moments[("FM", f)] = t
        t += HOLD
    t += 300
    for _ in range(3):
        lines.append("%d usb RM4" % t)
        t += 300
    t += HOLD
    for k in mw_khz:
        lines.append("%d usb RFA%d" % (t, k))
        moments[("MW", k)] = t
        t += HOLD
    lines.append("%d dump end" % (t + 100))
    with open(os.path.join(ROOT, "scripts", "bands.txt"), "w") as script:
        script.write("\n".join(lines) + "\n")
    return moments


def frames(path):
    """(moment ms, band byte, frequency code) of every 0x2D5 frame the firmware put on CAN1"""
    out = []
    with open(path, "rb") as f:
        for line in f.read().split(b"\n"):
            p = line.split(b" ")
            if len(p) > 10 and p[1] == b"ctx" and p[2] == b"1" and p[3] == b"2D5":
                out.append((int(p[0]) / 1e3, int(p[5], 16), int(p[9], 16) * 256 + int(p[10], 16)))
    return out


def codes_seen(sent, moments):
    """for every held value: the band bytes and the frequency codes of the frames sent while it was held"""
    got = {key: {} for key in moments}
    for moment, band, code in sent:
        for key, start in moments.items():
            if start + SETTLE <= moment < start + HOLD:
                got[key][band] = code
    return got


def mhz(f100):
    return "%.2f" % (f100 / 100.0)


def run(tree, trace):
    out = trace.replace(".trace", ".out")
    with open(out, "w") as log:
        subprocess.run(["./run_sim.sh", tree, "scripts/bands.txt", trace], cwd=ROOT, stdout=log, stderr=subprocess.STDOUT)
    return frames(trace)


moments = scenario()
a = codes_seen(run("baseline", os.path.join(ROOT, "traces", "baseline", "bands-baseline.trace")), moments)
b = codes_seen(run(PROJECT, os.path.join(ROOT, "traces", "candidate", "bands-candidate.trace")), moments)

exact = lambda f100: (f100 - 7600) // 5          # the formula of the head unit's app: (f * 100 - 7600) / 5
seen = [f for f in fm100 if a[("FM", f)] and b[("FM", f)]]
print("FM values seen on the bus from both firmwares: %d of %d" % (len(seen), len(fm100)))
old = [f for f in seen if set(a[("FM", f)].values()) != {exact(f)}]
print("values that the original firmware codes one 50 kHz step low: %d" % len(old))
if old:
    print("   below 82.00 MHz: %d, at or above 82.00 MHz: %d" % (sum(1 for f in old if f < 8200), sum(1 for f in old if f >= 8200)))
    print("   " + ", ".join(mhz(f) for f in old))
    step = lambda got, f: mhz(7600 + 5 * list(got[("FM", f)].values())[0])
    print("   for example %s MHz: the original sends the code of %s, the current one the code of %s" % (mhz(old[0]), step(a, old[0]), step(b, old[0])))
print("the current firmware codes every value exactly: %s" % all(set(b[("FM", f)].values()) == {exact(f)} for f in seen))
bands = lambda got: sorted({band for (kind, _), seen_codes in got.items() if kind == "FM" for band in seen_codes})
print("band byte of the FM phase: original %s, current %s" % (bands(a), bands(b)))
same = [k for k in mw_khz if a[("MW", k)] and a[("MW", k)] == b[("MW", k)]]
print("medium wave: the two firmwares send the same code for %d of %d values" % (len(same), len(mw_khz)))
for k in mw_khz:
    print("   %4d kHz: original %s, current %s" % (k, sorted(a[("MW", k)].items()), sorted(b[("MW", k)].items())))
