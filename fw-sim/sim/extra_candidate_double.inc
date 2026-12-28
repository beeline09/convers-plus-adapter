/*
 * extra_candidate_double.inc — the rewritten firmware of the round before the numbers became integers:
 * the same counters, and a state of doubles. Only to compare that round with the integer one.
 * Included into main_glue.c with -DMAIN_SIM_EXTRA.
 */
extern uint16_t mp3_track_number, mp3_track_count;

void simDumpState(const char *label) {
	char line[1024];
	snprintf(line, sizeof line, "%" PRIu64 " state %s mode=%d radioMode=%d fm=%.3f mw=%d station=%d ta=%d rds=%.8s track=%u count=%u folder=%.19s file=%.19s navi=%d naviText=%.8s dist=%.2f full=%.0f arrow=%02X%02X progress=%u volumes=%d,%d,%d,%d,%d lastPing=%lu\n",
		simNowUs(), label, (int) mode, (int) radioMode, radio_fm_freq, radio_mw_freq, radio_channel, radio_ta_enabled, radio_rds,
		mp3_track_number, mp3_track_count, mp3_folder_name, mp3_file_name, navi_enabled, navi_text,
		navi_distance_to_maneuver, navi_full_distance, navi_current_arrow.byte1, navi_current_arrow.byte2, navi_progress,
		main_volume, navi_volume, phone_volume, ta_volume, voice_volume, (unsigned long) lastPing);
	simDump(line);
}

void simExtraDump(void) {
	char line[512];
	snprintf(line, sizeof line, "%" PRIu64 " counters usbDropped=%lu usart1Dropped=%lu usart2Dropped=%lu can1TxDropped=%lu can2TxDropped=%lu can1RxDropped=%lu can2RxDropped=%lu uart2TxDropped=%lu usbQueued=%u usbSending=%u uart2Sending=%u can1Queued=%u can2Queued=%u\n",
		simNowUs(), (unsigned long) linesUsb.dropped, (unsigned long) linesUsart1.dropped, (unsigned long) linesUsart2.dropped,
		(unsigned long) can1Tx.dropped, (unsigned long) can2Tx.dropped, (unsigned long) can1Rx.dropped, (unsigned long) can2Rx.dropped,
		(unsigned long) uart2Tx.dropped, (unsigned) (usbTxWritten - usbTxRead), (unsigned) usbTxSending,
		(unsigned) uart2Tx.sending, (unsigned) can1Tx.count, (unsigned) can2Tx.count);
	simDump(line);
}
