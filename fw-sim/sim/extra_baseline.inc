/*
 * extra_baseline.inc — the state of the original firmware, for the "dump" step of a scenario.
 * Its numbers are doubles.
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
