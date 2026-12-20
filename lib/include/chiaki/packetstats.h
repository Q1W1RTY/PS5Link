// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_PACKETSTATS_H
#define CHIAKI_PACKETSTATS_H

#include "thread.h"
#include "seqnum.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct chiaki_packet_stats_sample_t
{
	uint64_t received;
	uint64_t lost;
	uint64_t measured_at_ms;
} ChiakiPacketStatsSample;

typedef struct chiaki_packet_stats_t
{
	ChiakiMutex mutex;

	// For generations of packets, i.e. where we know the number of expected packets per generation
	uint64_t gen_received;
	uint64_t gen_lost;

	// For sequential packets, i.e. where packets are identified by a sequence number
	ChiakiSeqNum16 seq_max;
	bool seq_initialized;
	uint64_t seq_expected;
	uint64_t seq_received;
	// Indexed by the wire sequence number; reused slots are cleared on advance.
	uint8_t seq_seen[8192];

	ChiakiPacketStatsSample latest_sample;
} ChiakiPacketStats;

CHIAKI_EXPORT ChiakiErrorCode chiaki_packet_stats_init(ChiakiPacketStats *stats);
CHIAKI_EXPORT void chiaki_packet_stats_fini(ChiakiPacketStats *stats);
// Reset the sequence baseline and snapshot when starting a new stream.
CHIAKI_EXPORT void chiaki_packet_stats_reset(ChiakiPacketStats *stats);
CHIAKI_EXPORT void chiaki_packet_stats_push_generation(ChiakiPacketStats *stats, uint64_t received, uint64_t lost);
CHIAKI_EXPORT void chiaki_packet_stats_push_seq(ChiakiPacketStats *stats, ChiakiSeqNum16 seq_num);
// Latest completed reporting window, or all zeroes before the first report.
CHIAKI_EXPORT ChiakiPacketStatsSample chiaki_packet_stats_get_latest(ChiakiPacketStats *stats);
// With reset=true, publish the window and preserve the high-water mark for continuity.
CHIAKI_EXPORT void chiaki_packet_stats_get(ChiakiPacketStats *stats, bool reset, uint64_t *received, uint64_t *lost);

#ifdef __cplusplus
}
#endif

#endif // CHIAKI_PACKETSTATS_H
