/*
 * scenario.c — runs one script against the firmware:
 *
 *     <ms> usb <text>                 a USB packet: the text and "\r\r", as the Android app writes it
 *     <ms> bt <text>                  the text and "\r" byte by byte on USART1, as a Bluetooth module sends it
 *     <ms> u2 <text>                  the same on USART2
 *     <ms> ore <1|2>                  an overrun error on the UART
 *     <ms> usbraw <bytes hex…>        a USB packet with exactly these bytes
 *     <ms> can <1|2> <id hex> <dlc> <bytes hex…>   a frame of another node on the bus
 *     <ms> echo <0|1>                 the CAN controllers do or do not receive their own frames
 *     <ms> ack <0|1>                  there is or is not anybody on the bus
 *     <ms> host <0|1>                 USB is or is not attached
 *     <ms> dump                       the state of the firmware is added to the trace
 *
 * usage: scenario <script> <trace> <tail ms> [echo 0|1] [ack 0|1] [host 0|1]
 *
 * V2_ONLY=1 in the environment: the tree speaks only the frames of protocol v2 (link_v2.c). A text command of
 * the script is turned into the frame the Android app sends for the same line (AdapterWire.kt), so one script
 * serves both trees; a line that is no command goes as text, and the firmware must ignore it. HELLO goes once
 * before the first command of every port, as the app sends it.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <inttypes.h>
#include "stm32f4xx_hal.h"
#include "main.h"
#include "defs.h"
#include "hal_sim.h"

typedef struct { uint64_t at; char *text; } Step;

#define MAX_STEPS 4096
static Step steps[MAX_STEPS];
static int stepCount;
static const char *tracePath;
static int echo = 1, ack = 1;

static void addStep(uint64_t at, const char *text) {
	if (stepCount == MAX_STEPS) abort();
	steps[stepCount].at = at;
	steps[stepCount].text = strdup(text);
	stepCount++;
}

static int byTime(const void *a, const void *b) {
	uint64_t x = ((const Step *) a)->at, y = ((const Step *) b)->at;
	return x < y ? -1 : x > y ? 1 : 0;
}

static int hexNibble(char c) {
	if (c >= '0' && c <= '9') return c - '0';
	if (c >= 'a' && c <= 'f') return c - 'a' + 10;
	if (c >= 'A' && c <= 'F') return c - 'A' + 10;
	return -1;
}

static void setBus(int bus) { simBus(bus, echo, ack); }

/* ---------- protocol v2: a text command of the script as the frame the app sends ---------- */

static int v2only;
static uint8_t appSeq;
static uint8_t helloSent;      /* bit 1 USB, 2 USART1, 4 USART2 */

static uint16_t crcStep(uint16_t crc, const uint8_t *data, uint16_t length) {
	for (uint16_t i = 0; i < length; i++) {
		crc = (uint16_t) (crc ^ (uint16_t) (data[i] << 8));
		for (int bit = 0; bit < 8; bit++) crc = (crc & 0x8000) ? (uint16_t) ((crc << 1) ^ 0x1021) : (uint16_t) (crc << 1);
	}
	return crc;
}

/* 0x00, COBS(type, number, length, payload, CRC), 0x00: the frame of one command */
static size_t frameBytes(uint8_t *out, uint8_t type, const uint8_t *payload, uint16_t length) {
	uint8_t body[700];
	body[0] = type;
	body[1] = appSeq++;
	body[2] = (uint8_t) length;
	body[3] = (uint8_t) (length >> 8);
	memcpy(body + 4, payload, length);
	uint16_t crc = crcStep(0xFFFF, body, (uint16_t) (length + 4));
	body[length + 4] = (uint8_t) crc;
	body[length + 5] = (uint8_t) (crc >> 8);
	size_t n = 0, codeAt;
	out[n++] = 0;
	codeAt = n++;
	uint8_t code = 1;
	for (uint16_t i = 0; i < length + 6; i++) {
		uint8_t b = body[i];
		if (b == 0) {
			out[codeAt] = code;
			codeAt = n++;
			code = 1;
			continue;
		}
		out[n++] = b;
		code++;
	}
	out[codeAt] = code;
	out[n++] = 0;
	return n;
}

static void put16(uint8_t *p, uint32_t v) { p[0] = (uint8_t) v; p[1] = (uint8_t) (v >> 8); }

/* A non-negative number with up to "decimals" digits behind the point, as the firmware's readNumber read it:
 * "101.4" with two decimals is 10140, "123.4" with one is 1234. -1 when the text does not start with digits */
static long readNumber(const char *s, int decimals) {
	if (*s < '0' || *s > '9') return -1;
	long value = 0;
	while (*s >= '0' && *s <= '9') {
		if (value > 100000) return -1;
		value = value * 10 + (*s++ - '0');
	}
	long scale = 1;
	for (int i = 0; i < decimals; i++) { value *= 10; scale *= 10; }
	if (*s == '.') {
		s++;
		while (scale > 1) {
			scale /= 10;
			if (*s >= '0' && *s <= '9') value += (*s++ - '0') * scale;
		}
		while (*s >= '0' && *s <= '9') s++;
	}
	return *s == 0 ? value : -1;
}

static int hex3(const char *s, unsigned *id) {
	int high = hexNibble(s[0]), mid = hexNibble(s[1]), low = hexNibble(s[2]);
	if (high < 0 || mid < 0 || low < 0) return 0;
	*id = (unsigned) ((high << 8) | (mid << 4) | low);
	return 1;
}

/* The bytes after the first word: groups " XX" */
static int hexList(const char *s, uint8_t *out, int max) {
	int count = 0;
	while (*s) {
		if (*s != ' ') return -1;
		int high = hexNibble(s[1]), low = hexNibble(s[2]);
		if (high < 0 || low < 0) return -1;
		if (count == max) return -1;
		out[count++] = (uint8_t) (high * 16 + low);
		s += 3;
	}
	return count;
}

/* A command of the built-in modes: "RM1", "RFF101.4", "RRText", "CTPFolder", "NTLeft", "VM12"... as MODE_CMD */
static size_t modeCommand(uint8_t *out, const char *s) {
	uint8_t payload[700];
	uint8_t cmd = 0;
	long value = -1;
	int decimals = 0, text = 0;
	const char *arg = s + 2;
	if (s[0] == 'R') {
		if (s[1] == 'M') cmd = 0x01; else if (s[1] == 'T') cmd = 0x02; else if (s[1] == 'C') cmd = 0x03;
		else if (s[1] == 'F' && s[2] == 'F') { cmd = 0x04; decimals = 2; arg = s + 3; }
		else if (s[1] == 'F' && s[2] == 'A') { cmd = 0x05; arg = s + 3; }
		else if (s[1] == 'R') { cmd = 0x06; text = 1; }
	} else if (s[0] == 'C') {
		if (s[1] == 'N') cmd = 0x10; else if (s[1] == 'C') cmd = 0x11;
		else if (s[1] == 'T' && s[2] == 'C' && s[3] == 0) cmd = 0x13;
		else if (s[1] == 'T' && s[2] && strchr("PFTAB", s[2])) { cmd = 0x12; text = 2; }
	} else if (s[0] == 'N') {
		if (s[1] == 'E') cmd = 0x20; else if (s[1] == 'M') cmd = 0x21;
		else if (s[1] == 'B') { cmd = 0x22; decimals = 2; } else if (s[1] == 'D') { cmd = 0x23; decimals = 1; }
		else if (s[1] == 'P') cmd = 0x24; else if (s[1] == 'A') cmd = 0x25;
		else if (s[1] == 'T') { cmd = 0x26; text = 1; }
	} else if (s[0] == 'V' && s[2] != 0) {
		const char *kinds = "MNPVT";
		const char *k = strchr(kinds, s[1]);
		if (k && s[1]) cmd = (uint8_t) (0x30 + (k - kinds));
	}
	if (cmd == 0 || s[1] == 0) return 0;
	uint16_t n = 0;
	payload[n++] = cmd;
	if (text) {
		if (text == 2) {
			/* the tag texts: P folder, F file, T track, A artist, B album - kinds 0..4 of the command */
			const char *kinds = "PFTAB";
			payload[n++] = (uint8_t) (strchr(kinds, s[2]) - kinds);
			arg = s + 3;
		}
		size_t length = strlen(arg);
		if (length > 500) return 0;
		memcpy(payload + n, arg, length);
		n = (uint16_t) (n + length);
	} else if (cmd != 0x13) {
		value = readNumber(arg, decimals);
		if (value < 0 || value > 0xFFFF) return 0;
		if (cmd == 0x01 || cmd == 0x02 || cmd == 0x20 || cmd == 0x21 || cmd == 0x24 || cmd == 0x25 || cmd >= 0x30) {
			payload[n++] = (uint8_t) value;
		} else {
			put16(payload + n, (uint32_t) value);
			n += 2;
		}
	}
	return frameBytes(out, 0x8A, payload, n);
}

/* The line as the app sends it: the frame's length, 0 when the line is no command */
static size_t commandFrame(uint8_t *out, const char *s) {
	uint8_t payload[700];
	unsigned id;
	if (s[0] == 'M' && s[1] >= '0' && s[1] <= '5' && s[2] == 0) {
		payload[0] = (uint8_t) (s[1] - '0');
		return frameBytes(out, 0x82, payload, 1);
	}
	if ((s[0] == 'P' || s[0] == 'Q') && hex3(s + 1, &id)) {
		const char *rest = s + 4;
		if (s[0] == 'P' && strcmp(rest, " 0") == 0) {
			put16(payload, id);
			return frameBytes(out, 0x84, payload, 2);
		}
		if (s[0] == 'Q' && (*rest == 0 || strcmp(rest, " 0") == 0)) {
			put16(payload, id);
			payload[2] = *rest == 0;
			return frameBytes(out, 0x86, payload, 3);
		}
		if (s[0] == 'P') {
			/* P<id> <period> <8 bytes as " XX"> */
			char *end;
			long period = strtol(rest, &end, 10);
			uint8_t bytes[8];
			if (rest == end || period < 0 || hexList(end, bytes, 8) != 8) return 0;
			put16(payload, id);
			put16(payload + 2, (uint32_t) period);
			memcpy(payload + 4, bytes, 8);
			return frameBytes(out, 0x83, payload, 12);
		}
	}
	if (s[0] == 'T') {
		uint8_t bytes[8];
		if (!hex3(s + 1, &id)) return 0;
		/* The cluster takes frames of eight bytes only: a line with fewer is no command, as in the text protocol */
		int count = hexList(s + 4, bytes, 8);
		if (count != 8) return 0;
		put16(payload, id);
		payload[2] = (uint8_t) count;
		memcpy(payload + 3, bytes, (size_t) count);
		return frameBytes(out, 0x87, payload, (uint16_t) (3 + count));
	}
	if (s[0] == 'A' && s[4] == '=') {
		if (!hex3(s + 1, &id)) return 0;
		char *end;
		long value = strtol(s + 5, &end, 10);
		if (s[5] == 0 || *end != 0 || value < 0 || value > 0xFF) return 0;
		put16(payload, id);
		payload[2] = (uint8_t) value;
		return frameBytes(out, 0x89, payload, 3);
	}
	if (strncmp(s, "SM ", 3) == 0) {
		/* SM <id hex> <flags> <message hex...>: the whole message at once */
		unsigned ident;
		long flags;
		char *end;
		ident = strtoul(s + 3, &end, 16);
		flags = strtol(end, &end, 10);
		int count = hexList(end, payload + 3, 600);
		if (count <= 0) return 0;
		put16(payload, ident);
		payload[2] = (uint8_t) flags;
		return frameBytes(out, 0x88, payload, (uint16_t) (3 + count));
	}
	return modeCommand(out, s);
}

static void sendFrame(int port, const uint8_t *frame, size_t length);

static void sendText(int port, const char *text) {
	uint8_t frame[800];
	size_t length = commandFrame(frame, text);
	if (length == 0) {
		/* No command: the line itself, with the line end of the port */
		char packet[1200];
		length = (size_t) snprintf(packet, sizeof packet, "%s%s", text, port == 0 ? "\r\r" : "\r");
		if (port == 0) simUsbPacket((const uint8_t *) packet, (uint16_t) length);
		else simUartBytes(port - 1, (const uint8_t *) packet, (uint16_t) length);
		return;
	}
	sendFrame(port, frame, length);
}

/* A frame to its port: the first one on every port is HELLO, as the app sends it */
static void sendFrame(int port, const uint8_t *frame, size_t length) {
	uint8_t bit = (uint8_t) (1 << port);
	if (!(helloSent & bit)) {
		uint8_t hello[64];
		size_t n = frameBytes(hello, 0x80, (const uint8_t *) "fw-sim", 6);
		if (port == 0) simUsbPacket(hello, (uint16_t) n); else simUartBytes(port - 1, hello, (uint16_t) n);
		helloSent |= bit;
	}
	if (port == 0) simUsbPacket(frame, (uint16_t) length); else simUartBytes(port - 1, frame, (uint16_t) length);
}

/* The variables behind the state belong to the firmware of the tree, and the original firmware keeps its
 * numbers as doubles while the rewritten one keeps them as integers: each tree gets its own include. */
static void dumpState(const char *label) {
	simDumpState(label);
	/* What only the rewritten firmware has: its counters of lost bytes and frames */
	simExtraDump();
}

static void perform(const Step *step) {
	char command[16];
	int used = 0;
	if (sscanf(step->text, "%15s%n", command, &used) != 1) return;
	const char *rest = step->text + used;
	while (*rest == ' ' || *rest == '\t') rest++;

	if (v2only && (strcmp(command, "usb") == 0 || strcmp(command, "bt") == 0 || strcmp(command, "u2") == 0)) {
		sendText(strcmp(command, "usb") == 0 ? 0 : strcmp(command, "bt") == 0 ? 1 : 2, rest);
	} else if (strcmp(command, "usb") == 0 || strcmp(command, "bt") == 0 || strcmp(command, "u2") == 0) {
		char packet[1200];
		int length = snprintf(packet, sizeof packet, "%s%s", rest, strcmp(command, "usb") == 0 ? "\r\r" : "\r");
		if (strcmp(command, "usb") == 0) {
			simUsbPacket((const uint8_t *) packet, (uint16_t) length);
		} else {
			simUartBytes(strcmp(command, "bt") == 0 ? 0 : 1, (const uint8_t *) packet, (uint16_t) length);
		}
	} else if (strcmp(command, "usbraw") == 0) {
		/* The bytes in hex, several frames in one packet, or a line without its end */
		uint8_t bytes[1200];
		int count = 0;
		for (const char *p = rest; *p;) {
			p += strspn(p, " \t");
			int high = hexNibble(p[0]), low = p[0] ? hexNibble(p[1]) : -1;
			if (high < 0 || low < 0) break;
			if (count == (int) sizeof bytes) break;
			bytes[count++] = (uint8_t) (high * 16 + low);
			p += 2;
		}
		if (v2only) {
			/* Bytes that are lines of text - "M2\r\rCN5\r\r", two commands in one packet: every line becomes
			 * the frame the app sends for it, and the frames go in one packet too. Other bytes go as they are */
			int text = 1;
			for (int i = 0; i < count; i++) {
				if (bytes[i] != 13 && bytes[i] != 10 && (bytes[i] < 0x20 || bytes[i] > 0x7E)) text = 0;
			}
			if (text) {
				uint8_t packet[4096];
				size_t total = 0;
				int at = 0, every = 1;
				while (at < count) {
					int end = at;
					while (end < count && bytes[end] != 13 && bytes[end] != 10) end++;
					if (end > at) {
						char line[1200];
						memcpy(line, bytes + at, (size_t) (end - at));
						line[end - at] = 0;
						size_t n = commandFrame(packet + total, line);
						if (n == 0) { every = 0; break; }
						total += n;
					}
					at = end;
					while (at < count && (bytes[at] == 13 || bytes[at] == 10)) at++;
				}
				if (every && total != 0) {
					sendFrame(0, packet, total);
					return;
				}
			}
		}
		simUsbPacket(bytes, (uint16_t) count);
	} else if (strcmp(command, "ore") == 0) {
		simUartOverrun(atoi(rest) == 2 ? 1 : 0);
	} else if (strcmp(command, "can") == 0) {
		int bus, dlc, after = 0;
		unsigned id;
		if (sscanf(rest, "%d %x %d%n", &bus, &id, &dlc, &after) != 3) abort();
		uint8_t data[8] = { 0 };
		const char *p = rest + after;
		for (int i = 0; i < dlc && i < 8; i++) {
			p += strspn(p, " \t");
			int high = hexNibble(p[0]), low = hexNibble(p[1]);
			if (high < 0 || low < 0) break;
			data[i] = (uint8_t) (high * 16 + low);
			p += 2;
		}
		simCanFrame(bus == 2 ? 1 : 0, id, (uint8_t) dlc, data);
	} else if (strcmp(command, "echo") == 0) {
		echo = atoi(rest);
		setBus(0), setBus(1);
	} else if (strcmp(command, "ack") == 0) {
		ack = atoi(rest);
		setBus(0), setBus(1);
	} else if (strcmp(command, "host") == 0) {
		simUsbHost(atoi(rest));
	} else if (strcmp(command, "dump") == 0) {
		dumpState(rest);
	}
}

int main(int argc, char **argv) {
	if (argc < 4) {
		fprintf(stderr, "usage: scenario <script> <trace> <tail ms> [echo 0|1] [ack 0|1] [host 0|1]\n");
		return 2;
	}
	tracePath = argv[2];
	v2only = getenv("V2_ONLY") != NULL;
	if (getenv("CPU_US")) simCpuPerPass((uint32_t) atoi(getenv("CPU_US")));
	echo = argc > 4 ? atoi(argv[4]) : 1;
	ack = argc > 5 ? atoi(argv[5]) : 1;
	SimConfig config = { echo, ack, argc > 6 ? atoi(argv[6]) : 1, argv[2] };

	FILE *script = fopen(argv[1], "r");
	if (!script) { perror(argv[1]); return 2; }
	char line[2048];
	while (fgets(line, sizeof line, script)) {
		if (line[0] == '#' || line[0] == '\n') continue;
		char *end;
		uint64_t at = strtoull(line, &end, 10);
		while (*end == ' ' || *end == '\t') end++;
		size_t length = strlen(end);
		while (length > 0 && (end[length - 1] == '\n' || end[length - 1] == '\r')) end[--length] = 0;
		if (length > 0) addStep(at * 1000, end);
	}
	fclose(script);
	qsort(steps, stepCount, sizeof steps[0], byTime);

	simSetup(&config);
	uint64_t endUs = ((stepCount ? steps[stepCount - 1].at / 1000 : 0) + (uint64_t) atoi(argv[3])) * 1000;
	int i = 0;
	/* The loop turns by itself, paying the processor time of every turn; only a turn that costs
	 * nothing at all is pushed forward to the next step, so that time never stands still */
	while (simNowUs() < endUs) {
		uint64_t before = simNowUs();
		simPass();
		if (simNowUs() == before) {
			uint64_t next = i < stepCount ? steps[i].at : endUs;
			simAdvanceTo(next < endUs ? next : endUs);
		}
		while (i < stepCount && simNowUs() >= steps[i].at && simNowUs() < endUs) perform(&steps[i++]);
	}

	const SimStats *s = simStats();
	char summary[1024];
	snprintf(summary, sizeof summary, "%" PRIu64 " end passes=%" PRIu64 " busyUs=%" PRIu64 " sleepUs=%" PRIu64 " maxPassUs=%" PRIu64 " tx1=%" PRIu64 " tx2=%" PRIu64 " drop1=%" PRIu64 " drop2=%" PRIu64 " rxlost1=%" PRIu64 " rxlost2=%" PRIu64 " uin=%" PRIu64 ",%" PRIu64 " ulost=%" PRIu64 ",%" PRIu64 " uout=%" PRIu64 ",%" PRIu64 " usbin=%" PRIu64 " usbout=%" PRIu64 "\n",
		simNowUs(), s->passes, s->busyUs, s->sleepUs, s->maxPassUs, s->canTx[0], s->canTx[1], s->canNoMailbox[0], s->canNoMailbox[1],
		s->canRxLost[0], s->canRxLost[1], s->uartBytesIn[0], s->uartBytesIn[1], s->uartBytesLostIn[0], s->uartBytesLostIn[1],
		s->uartBytesOut[0], s->uartBytesOut[1], s->usbPacketsIn, s->usbBytesOut);
	simDump(summary);
	printf("turns of the loop %llu, busy %.1f ms (%.1f %%), asleep %.1f ms, longest turn %llu us, CAN1 tx %llu (refused %llu), CAN2 tx %llu, UART bytes lost %llu,%llu, watchdog fed %llu missed %llu\n",
		(unsigned long long) s->passes, s->busyUs / 1000.0, simNowUs() ? s->busyUs * 100.0 / simNowUs() : 0.0, s->sleepUs / 1000.0, (unsigned long long) s->maxPassUs,
		(unsigned long long) s->canTx[0], (unsigned long long) s->canNoMailbox[0], (unsigned long long) s->canTx[1],
		(unsigned long long) s->uartBytesLostIn[0], (unsigned long long) s->uartBytesLostIn[1],
		(unsigned long long) s->watchdogFeeds, (unsigned long long) s->watchdogMisses);
	return 0;
}
