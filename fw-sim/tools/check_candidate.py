# usage: check_candidate.py <dir with <scenario>-candidate.trace and <scenario>-candidate.out>
#
# What the rewritten firmware must do in every scenario, checked on the traces:
#   the processor is never held by the loop, the watchdog is fed on every turn,
#   nothing that arrived is lost (except where the scenario floods on purpose),
#   the bus is never flooded, and the state at the checkpoints is the one the commands ask for.
import re
import sys
from collections import Counter

D = sys.argv[1]
# scenario -> checkpoint -> the fields the commands must have produced.
# Where a scenario is not listed, the state is the one of the original firmware: compare_traces.py checks that.
EXPECTED = {
    "smoke": {"nav": "mode=0 radioMode=1 fm=101.400 station=3 rds=Test navi=1 naviText=Left dist=1.20 full=0 arrow=0009 progress=0"},
    "bridge": {"bridge": "fm=101.500"},
    "burst": {"burst_radio": "mode=0 radioMode=1 fm=101.400 station=3 rds=Test navi=1 naviText=Left arrow=0009",
              "burst_mp3": "mode=1 track=5 volumes=12,3,-1,-1,-1"},
    # after_noise: with protocol v2 the frames are delimited by 0x00, so the 384 bytes of noise no longer swallow
    # the command behind them (the text protocol lost it: "AAA...AM2" was one line) - M2 sticks, mode 1 is MP3
    "faults": {"after_noise": "mode=1",
               "after_overrun_usart1": "mode=2 navi=0",
               "after_overrun_usart1_again": "mode=2 navi=1",
               "after_overrun_usart2": "mode=4 navi=1"},
    "nobus": {"bus_dead": "radioMode=1 fm=101.400", "bus_back": "radioMode=1 fm=101.400"},
    "errorping": {"after_error": "mode=0", "after_long_error": "mode=0", "after_error_at_ping": "mode=0 fm=74.000",
                  "after_volume": "volumes=-1,-1,-1,-1,-1"},
    "modeswitch": {"mp3_then_radio": "mode=0 radioMode=0"},
}
FLOOD_OK = {"faults"}     # 384 bytes of noise in one instant: more than the 128-byte ring holds
STALL_OK = {"nobus"}     # nobody on the bus to answer: what was queued for it is stale and is thrown away
# protocol v2 has no texts of errors: a command with bad arguments is refused with an ACK, and the second byte of
# its detail names the command - the FM frequency (0x04), MW/LW (0x05), a volume (0x30). How often "errorping" asks
ERROR_ACKS = (("bad arguments (command 04)", 2), ("bad arguments (command 05)", 1), ("bad arguments (command 30)", 2))

# the scenario "clusterlist" itself asks for 51 frames in one second: eight answers in 8 ms and the requests
MAX_FRAMES_PER_SECOND = 60
scenarios = ["smoke", "modes", "bridge", "burst", "faults", "nobus", "volumes", "random", "errorping", "modeswitch", "clusterlist"]
failed = []


def isotp_messages(frames):
    """Messages reassembled from the frames of one CAN id in order [(time, id, bytes)], ISO-TP with
    12-bit lengths: a first frame 1n and consecutive frames 2n with their numbers - [(message, the
    moment of its last frame)]. A message that never came out whole is (None, ...), so that a broken
    one is told from a complete one."""
    out, msg, expected, length, end = [], None, None, 0, 0
    for time, _, data in frames:
        kind = data[0] >> 4
        if kind == 1:
            if msg is not None:
                out.append((None, end))
            length = ((data[0] & 0xF) << 8) | data[1]
            msg, expected, end = bytearray(data[2:8]), 1, time
            if len(msg) >= length:
                out.append((bytes(msg[:length]), time))
                msg = None
        elif kind == 2 and msg is not None:
            if (data[0] & 0xF) != expected:
                out.append((None, end))
                msg = None
                continue
            msg += data[1:8]
            expected = (expected + 1) & 0xF
            end = time
            if len(msg) >= length:
                out.append((bytes(msg[:length]), time))
                msg = None
        elif kind == 0:
            if msg is not None:
                out.append((None, end))
                msg = None
            out.append((bytes(data[1:1 + (data[0] & 0xF)]), time))
    if msg is not None:
        out.append((None, end))
    return out

print("%-9s %-15s %7s %8s %-13s %-8s %-13s %-10s %s" % ("scenario", "busiest second", "busy %", "turn us", "watchdog", "rx lost", "tx lost", "debug lost", "verdict"))
for name in scenarios:
    problems = []
    import os
    if not (os.path.exists(D + "/" + name + "-candidate.out") and os.path.exists(D + "/" + name + "-candidate.trace")):
        print("%-9s not run" % name)
        continue
    summary = open(D + "/" + name + "-candidate.out", encoding="utf-8").read()
    turns = int(re.search(r"turns of the loop (\d+)", summary).group(1))
    busy = float(re.search(r"busy [0-9.]+ ms \(([0-9.]+) %\)", summary).group(1))
    longest = int(re.search(r"longest turn (\d+) us", summary).group(1))
    fed, missed = (int(x) for x in re.search(r"watchdog fed (\d+) missed (\d+)", summary).groups())

    frames, can1, counters, states = [], [], [], {}
    with open(D + "/" + name + "-candidate.trace", encoding="utf-8", errors="replace") as f:
        for line in f:
            p = line.split(" ")
            if len(p) > 2 and p[1] == "ctx" and p[2] == "1":
                frames.append(int(p[0]))
                can1.append((int(p[0]), int(p[3], 16), bytes(int(x, 16) for x in p[5:5 + int(p[4])])))
            elif len(p) > 2 and p[1] == "counters":
                counters.append({k: int(v) for k, v in (kv.split("=") for kv in p[2:])})
            elif len(p) > 2 and p[1] == "state":
                states[p[2]] = dict(kv.split("=", 1) for kv in p[3:] if "=" in kv)

    perSecond = Counter(t // 1000000 for t in frames)
    busiest = max(perSecond.values()) if perSecond else 0
    rxLost = sum(c["can1RxDropped"] + c["can2RxDropped"] for c in counters)
    uartLost = sum(c["uart2TxDropped"] for c in counters)
    usbLost = counters[-1]["usbDropped"] if counters else 0
    cmdLost = sum(c["usart1Dropped"] + c["usart2Dropped"] for c in counters)
    txLost = sum(c["can1TxDropped"] + c["can2TxDropped"] for c in counters)
    debugLost = sum(c["uart2TxDropped"] + c["usbTxDropped"] for c in counters)
    pendingErrors = 0          # protocol v2 keeps no error text waiting for an output

    # the text of both debug outputs, joined; and every message that left USB with the moment it started
    # (a USB packet is written to the trace when it starts, a message of UART2 - when it has left)
    text = {"usb": b"", "uart": b""}
    usbMessages = []
    with open(D + "/" + name + "-candidate.trace", "rb") as f:
        for line in f.read().split(b"\n"):
            p = line.split(b" ", 2)
            if len(p) == 3 and p[1] == b"usbout":
                text["usb"] += p[2]
                if p[2].startswith(b'{"SystemHealth"'):
                    usbMessages.append([int(p[0]), b""])
                elif usbMessages:
                    usbMessages[-1][1] += p[2]
            elif len(p) == 3 and p[1] == b"uout":
                text["uart"] += line.split(b" ", 3)[3]

    if busiest > MAX_FRAMES_PER_SECOND:
        problems.append("%d frames of CAN1 in one second" % busiest)
    if busy > 6.0:
        problems.append("processor busy %.1f %% of the time" % busy)
    if longest > 150:
        problems.append("a turn of the loop took %d us" % longest)
    if fed != turns or missed:
        problems.append("watchdog fed %d times of %d turns, missed %d" % (fed, turns, missed))
    if rxLost or uartLost:
        problems.append("lost %d received CAN frames, %d debug bytes to UART2" % (rxLost, uartLost))
    if cmdLost:
        problems.append("lost %d command bytes" % cmdLost)
    if txLost and name not in STALL_OK:
        problems.append("%d frames queued for the buses were dropped" % txLost)
    if debugLost:
        problems.append("%d debug messages were dropped" % debugLost)
    if pendingErrors:
        problems.append("an error message is still waiting to go out")
    if name == "errorping":
        # only the port the commands came on (USB) is spoken to in protocol v2: it refuses every bad command at once
        for message, times in ERROR_ACKS:
            if text["usb"].count(message.encode()) != times:
                problems.append("usb carried %s %r" % (text["usb"].count(message.encode()), message))
        if text["uart"].count(b"ACK"):
            problems.append("uart carried %d ACKs: only the port that asked is answered" % text["uart"].count(b"ACK"))
    if usbLost and name not in FLOOD_OK:
        problems.append("lost %d USB bytes" % usbLost)
    if name == "clusterlist":
        # the reverse channel is a relay: every command of the cluster reaches the application on every
        # output as often as it was sent - among them the request of the USB module's list, 0x1FC, whose identical
        # frames follow each other within half a second; a status frame that did not change goes at most twice
        # a second; a frame the cluster does not ask with is not carried at all
        entry = lambda ident, name: bytes([ident >> 8, ident & 0xFF]) + name + bytes(9)
        for event, times in ((b"CH 1F3 28 00 31 00 00 04 03 00", 2), (b"CH 1F3 80 00 60 00 80 44 02 01", 1),
                             (b"CH 1F0 02 00 00 06 00 00 00 00", 2),
                             (b"CH 1F9 01 02 03 04 05 06 07 08", 1), (b"CH 1F9 01 02 03 04 05 06 07 09", 2),
                             (b"CH 1FC 00 00 00 00 00 00 00 01", 3)):
            # protocol v2: the events go to the port that spoke - USB here; the UARTs said nothing and get nothing
            for channel, factor in (("usb", 1), ("uart", 0)):
                if text[channel].count(event) != factor * times:
                    problems.append("%s carried %r %d times, %d expected" % (
                        channel, event[:6], text[channel].count(event), factor * times))
        if text["usb"].count(b"CH 3B3"):
            problems.append("usb carried a frame the cluster does not ask with")
        # of the three wrongly written T commands only one is a command at all for the adapter - the id 0x800 is
        # not of the car bus and is refused; the two others are no frame and are ignored without a word
        if text["usb"].count(b"bad arguments") != 1:
            problems.append("usb refused %d commands, 1 expected" % text["usb"].count(b"bad arguments"))
        # the answer goes onto the bus exactly as the application built it, frame by frame; the message
        # the application left unfinished is the only broken one on the id
        answer = bytes([0x37, 0x00, 0x0F, 0x03]) + entry(0, b"Track 001") \
            + entry(1, b"\x92\x65\x63\xAA\xF7\x20\x9F\x9D\x61") + entry(2, b"Third")
        link = [f for f in can1 if f[1] == 0x4C1]
        messages = isotp_messages(link)
        if [m for m, _ in messages if m and m[0] == 0x37] != [answer]:
            problems.append("the list answer 0x37 is not the message the application sent")
        broken = [end for m, end in messages if m is None]
        if len(broken) != 1:
            problems.append("%d messages on 0x4C1 did not come out whole, 1 left unfinished by the application" % len(broken))
        # while the unfinished message lasts (a second after its last frame) the tags of the adapter,
        # that share the id, wait; then the changed one goes out first
        waiting = [f for f in link if (broken[0] if broken else 4510000) < f[0] < 5500000]
        if waiting:
            problems.append("%d frames of the adapter on 0x4C1 while the message of the application lasted" % len(waiting))
        resumed = [f for f in link if f[0] >= 5500000]
        if not resumed or resumed[0][2][0] != 0x10 or resumed[0][2][2] != 0x0B:
            problems.append("after the message of the application the folder tag did not go out first")
        # navigation: the block "off" at the start; from NE1 to NE0 the block with the arrow goes out
        # whole every half second (the cluster forgets it in about 1.2 s); "off" again on NE0
        blocks = isotp_messages([f for f in can1 if f[1] == 0x4C0])
        off, going = b"\x22\x01\x00\x00\x00\x01\x01\x00", b"\x22\x00\x00\x00\xFF\x01\x00\x09"
        if not blocks or blocks[0][0] != off or blocks[-1][0] != off \
                or any(m != going for m, _ in blocks[1:-1]):
            problems.append("the blocks of navigation on 0x4C0 are not: \"off\", the arrow block every half second, \"off\" - %d blocks" % len(blocks))
        else:
            gaps = [b[1] - a[1] for a, b in zip(blocks[1:-1], blocks[2:-1])]
            if any(not 450000 <= gap <= 600000 for gap in gaps):
                problems.append("the arrow block of navigation went out %d ms apart, every 500 expected" % (
                    min(gaps) // 1000 if gaps else 0))
    for label, expected in EXPECTED.get(name, {}).items():
        got = states.get(label, {})
        for kv in expected.split(" "):
            key, value = (kv.split("=", 1) + [""])[:2]
            # the text of RDS and navigation is padded with spaces to the full length
            if got.get(key, "").rstrip(" ") != value:
                problems.append("%s: %s is %r, the commands ask for %r" % (label, key, got.get(key), value))

    if problems:
        failed.append(name)
    print("%-9s %-15s %7.1f %8d %-13s %-8s %-13s %-10s %s" % (
        name, "%d frames" % busiest, busy, longest, "%d/%d" % (fed, turns), rxLost or "-", txLost or "-",
        debugLost or "-", "ok" if not problems else "FAILED"))
    for text in problems:
        print("         - " + text)

sys.exit(1 if failed else 0)
