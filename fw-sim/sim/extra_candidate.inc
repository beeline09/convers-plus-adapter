/*
 * extra_candidate.inc — what only the rewritten firmware has: its state for the "dump" step of a scenario,
 * written in the text format of the original firmware, and its counters of lost bytes and frames.
 * Its numbers are integers: the frequency is in hundreds of kilohertz, the distance to the maneuver in
 * hundreds of metres, the whole distance in tenths of a kilometre.
 * Included into main_glue.c with -DMAIN_SIM_EXTRA when the tree is the rewritten one.
 */
extern uint16_t mp3_track_number, mp3_track_count;

void simDumpState(const char *label) {
	/* The same text as the original firmware wrote from its doubles: 101.400, 1.20, 1234 */
	char distance[24], full[24];
	snprintf(distance, sizeof distance, "%lu.%02lu", (unsigned long) (navi_distance_x100 / 100), (unsigned long) (navi_distance_x100 % 100));
	snprintf(full, sizeof full, "%lu", (unsigned long) navi_full_distance_x10);

	char line[1024];
	snprintf(line, sizeof line, "%" PRIu64 " state %s mode=%d radioMode=%d fm=%lu.%02lu0 mw=%d station=%d ta=%d rds=%.8s track=%u count=%u folder=%.19s file=%.19s navi=%d naviText=%.8s dist=%s full=%s arrow=%02X%02X progress=%u volumes=%d,%d,%d,%d,%d lastPing=%lu\n",
		simNowUs(), label, (int) mode, (int) radioMode,
		(unsigned long) (radio_fm_x100 / 100), (unsigned long) (radio_fm_x100 % 100), radio_mw_freq, radio_channel,
		radio_ta_enabled, radio_rds, mp3_track_number, mp3_track_count, mp3_folder_name, mp3_file_name,
		navi_enabled, navi_text, distance, full, navi_current_arrow.byte1, navi_current_arrow.byte2, navi_progress,
		main_volume, navi_volume, phone_volume, ta_volume, voice_volume, (unsigned long) lastPing);
	simDump(line);
}

void simExtraDump(void) {
	char line[512];
	snprintf(line, sizeof line, "%" PRIu64 " counters usbDropped=%lu usart1Dropped=%lu usart2Dropped=%lu can1TxDropped=%lu can2TxDropped=%lu can1RxDropped=%lu can2RxDropped=%lu uart2TxDropped=%lu usbTxDropped=%lu errorExist=%u uart2Busy=%u usbReady=%u usbBusy=%u can1Queued=%u can2Queued=%u\n",
		simNowUs(), (unsigned long) linesUsb.dropped, (unsigned long) linesUsart1.dropped, (unsigned long) linesUsart2.dropped,
		(unsigned long) can1Tx.dropped, (unsigned long) can2Tx.dropped, (unsigned long) can1Rx.dropped, (unsigned long) can2Rx.dropped,
		(unsigned long) uart2Tx.dropped, (unsigned long) usbTx.dropped, 0u,
		(unsigned) (uart2Tx.length != 0), (unsigned) usbTx.ready, (unsigned) (usbTx.length != 0),
		(unsigned) can1Tx.count, (unsigned) can2Tx.count);
	simDump(line);
}
