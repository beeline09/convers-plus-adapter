# usage: mapsize.py <map file> — flash and RAM per component, from the section list of a GNU ld map
import sys, re, collections
lines = open(sys.argv[1], errors="replace").read().splitlines()
flash = collections.Counter(); ram = collections.Counter(); per_obj = collections.defaultdict(lambda: [0, 0])
i = 0
while i < len(lines) - 1:
    m1 = re.match(r"^\s+(\.[A-Za-z0-9_.]+)\s*$", lines[i])
    m2 = re.match(r"^\s+(0x[0-9a-f]+)\s+(0x[0-9a-f]+)\s+(\S+\.(?:o|a)\S*)\s*$", lines[i + 1])
    if m1 and m2 and m2.group(1) != "0x00000000":   # address 0 = discarded by the linker
        sec, size, obj = m1.group(1), int(m2.group(2), 16), m2.group(3)
        obj = re.sub(r"^(\.\./|/private/tmp/\S+/)", "", obj)
        if re.match(r"\.(text|rodata|glue_7|ARM\.attributes|init|fini|preinit|data)\b", sec) and not sec.startswith(".debug"):
            flash[obj] += size; per_obj[obj][0] += size
        elif re.match(r"\.(bss|data|noinit|ccmram|_user_heap_stack|ram)\b", sec) and not sec.startswith(".debug"):
            # .data counts in RAM too (it is loaded to flash and copied)
            ram[obj] += size; per_obj[obj][1] += size
        elif sec.startswith(".ARM.exidx"):
            flash[obj] += size; per_obj[obj][0] += size
    i += 1

def group(obj):
    o = obj.lower()
    if re.search(r"libc|libm|libgcc|libc_nano|lib_a-|crt[0-9i]|nano", o): return "C library and GCC runtime (printf, strtod, double, startup)"
    if re.search(r"core/src/(aux_worker|codetable|defs|message_parser|mp3_worker|navi_worker|radio_worker|reverse_channel|volumes_worker|main)\.o", o): return "project logic: main.c + workers + parser + code table"
    if "core/src/" in o: return "project glue: CubeMX init, interrupt vectors, HAL hooks"
    if re.search(r"usb_device|middlewares|usbd", o): return "USB device stack"
    if re.search(r"drivers/|stm32f4xx_(hal|ll)", o): return "STM32 HAL"
    if "startup" in o: return "startup code"
    return "other: " + obj

agg = collections.defaultdict(lambda: [0, 0])
objs = collections.defaultdict(list)
for obj in set(flash) | set(ram):
    g = group(obj)
    agg[g][0] += per_obj[obj][0]; agg[g][1] += per_obj[obj][1]; objs[g].append(obj)
tf = sum(v[0] for v in agg.values()); tr = sum(v[1] for v in agg.values())
print(f"{'component':58s} {'flash':>7s} {'share':>6s} {'RAM':>7s}")
for g, v in sorted(agg.items(), key=lambda kv: -kv[1][0]):
    print(f"{g[:58]:58s} {v[0]:7d} {100.0*v[0]/tf:5.1f}% {v[1]:7d}")
print(f"{'TOTAL':58s} {tf:7d} {'':6s} {tr:7d}")
if len(sys.argv) > 2:
    print()
    print("largest objects:")
    for obj, (f, r) in sorted(per_obj.items(), key=lambda kv: -kv[1][0])[:int(sys.argv[2])]:
        print(f"  {f:7d} flash {r:6d} ram   {obj}")
