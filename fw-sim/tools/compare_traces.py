# usage: compare_traces.py <baseline.trace> <candidate.trace> [--verbose]
#
# Puts two traces of one scenario side by side:
#   - what went on the buses: for every bus and id the frames, their distinct payloads, and how often
#     each payload repeats; a payload that only one of the firmwares sends is listed
#   - the state of the firmware at the checkpoints ("state" lines): field by field
#   - the text that went to the host ("usbout" and "uout" lines), joined and split into lines
# The original firmware is known to lose commands and to flood the bus, so differences are reported,
# not judged: the list is what a person reads.
import re
import statistics
import sys
from collections import Counter, defaultdict


def read(path):
    frames = []          # (us, bus, id, dlc, bytes)
    states = defaultdict(list)    # label -> [(us, {field: value})]
    out = {"usb": [], 1: [], 2: []}
    events = Counter()
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            parts = line.rstrip("\n").split(" ")
            kind = parts[1] if len(parts) > 1 else ""
            if kind in ("ctx", "crx", "cdrop"):
                events[kind] += 1
                if kind == "ctx":
                    frames.append((int(parts[0]), int(parts[2]), parts[3], int(parts[4]), " ".join(parts[5:5 + int(parts[4])])))
            elif kind == "state":
                fields = dict(p.split("=", 1) for p in parts[3:] if "=" in p)
                states[parts[2]].append((int(parts[0]), fields))
            elif kind == "usbout":
                out["usb"].append((int(parts[0]), line[len(parts[0]) + 1 + 7:]))
            elif kind == "uout":
                out[int(parts[2])].append((int(parts[0]), line[len(parts[0]) + 1 + 5 + 2:]))
            elif kind == "end":
                events["end"] += 1
    return frames, states, out, events


def periods(frames):
    """Median interval between two frames with the same payload, per bus and id."""
    last = {}
    gaps = defaultdict(list)
    for us, bus, ident, dlc, data in frames:
        key = (bus, ident, data)
        if key in last:
            gaps[(bus, ident)].append(us - last[key])
        last[key] = us
    return {k: statistics.median(v) / 1000.0 for k, v in gaps.items() if len(v) >= 3}


def compare(name, base, cand, verbose):
    bf, bs, bo, be = read(base)
    cf, cs, co, ce = read(cand)
    print("=" * 100)
    print("%s: frames on the buses  baseline %d  candidate %d" % (name, len(bf), len(cf)))
    keys = sorted({(b, i) for _, b, i, _, _ in bf} | {(b, i) for _, b, i, _, _ in cf}, key=lambda k: (k[0], int(k[1], 16)))
    bp, cp = periods(bf), periods(cf)
    bcount = Counter((b, i, d) for _, b, i, _, d in bf)
    ccount = Counter((b, i, d) for _, b, i, _, d in cf)
    for bus, ident in keys:
        bset = {d for (b, i, d) in bcount if b == bus and i == ident}
        cset = {d for (b, i, d) in ccount if b == bus and i == ident}
        nb = sum(bcount[(bus, ident, d)] for d in bset)
        nc = sum(ccount[(bus, ident, d)] for d in cset)
        flag = "" if bset == cset else ("  PAYLOADS DIFFER" if bset and cset else "  ONLY ONE SIDE")
        print("  CAN%d %s: baseline %4d frames / %2d payloads, repeat every %6s ms   candidate %4d frames / %2d payloads, repeat every %6s ms%s"
              % (bus, ident, nb, len(bset), ("%.0f" % bp[(bus, ident)]) if (bus, ident) in bp else "-", nc, len(cset),
                 ("%.0f" % cp[(bus, ident)]) if (bus, ident) in cp else "-", flag))
        if verbose and bset != cset:
            for d in sorted(bset - cset):
                print("        only baseline  x%-4d %s" % (bcount[(bus, ident, d)], d))
            for d in sorted(cset - bset):
                print("        only candidate x%-4d %s" % (ccount[(bus, ident, d)], d))

    # ---- the state at the checkpoints
    print("  state at the checkpoints:")
    labels = [l for l in bs if l in cs]
    same = 0
    for label in labels:
        for (t1, f1), (t2, f2) in zip(bs[label], cs[label]):
            diff = {k: (f1.get(k), f2.get(k)) for k in sorted(set(f1) | set(f2)) if f1.get(k) != f2.get(k)}
            if diff:
                print("    %-8s differs:" % label, ", ".join("%s %s -> %s" % (k, a, b) for k, (a, b) in diff.items()))
            else:
                same += 1
    print("    %d checkpoints identical, %d with differences" % (same, sum(len(bs[l]) for l in labels) - same))

    # ---- what went to the host
    for stream in ("usb", 2):
        btext = "".join(t for _, t in bo[stream])
        ctext = "".join(t for _, t in co[stream])
        blines = [l for l in btext.split("\r\n") if l]
        clines = [l for l in ctext.split("\r\n") if l]
        norm = lambda l: re.sub(r'"Uptime":\d+', '"Uptime":N', l)
        bset, cset = Counter(norm(l) for l in blines), Counter(norm(l) for l in clines)
        print("  %s to the host: baseline %d lines, candidate %d lines; %s"
              % ("USB" if stream == "usb" else "UART2", len(blines), len(clines),
                 "the same texts" if bset == cset else "TEXTS DIFFER"))
        if bset != cset:
            for l in sorted(set(bset) | set(cset)):
                if bset[l] != cset[l]:
                    print("      baseline x%d candidate x%d  %s" % (bset[l], cset[l], l[:150]))
    return {"frames": (len(bf), len(cf)), "events": (be, ce)}


if __name__ == "__main__":
    verbose = "--verbose" in sys.argv
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    compare(args[0].split("/")[-1].replace("-baseline.trace", ""), args[0], args[1], verbose)
