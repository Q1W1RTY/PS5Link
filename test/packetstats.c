// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL
#include <chiaki/packetstats.h>
#include <inttypes.h>
#include <stdio.h>

#define CONCURRENT_PACKETS (2 * 65536u)

static int check(ChiakiPacketStats *stats, bool reset, uint64_t expected_received,
	uint64_t expected_lost, const char *description)
{
	uint64_t received, lost;
	chiaki_packet_stats_get(stats, reset, &received, &lost);
	if(received == expected_received && lost == expected_lost)
		return 0;
	fprintf(stderr, "%s: received=%" PRIu64 " lost=%" PRIu64 "\n", description, received, lost);
	return 1;
}

static void *push_packets(void *data)
{
	ChiakiPacketStats *stats = data;
	for(unsigned i = 0; i < CONCURRENT_PACKETS; ++i)
	{
		const ChiakiSeqNum16 seq = (ChiakiSeqNum16)i;
		chiaki_packet_stats_push_seq(stats, seq);
		chiaki_packet_stats_push_seq(stats, seq);
	}
	return NULL;
}

int main(void)
{
	ChiakiPacketStats stats;
	if(chiaki_packet_stats_init(&stats) != CHIAKI_ERR_SUCCESS)
		return 1;
	int failed = 0;
	failed |= check(&stats, true, 0, 0, "Empty window");
	for(unsigned seq = 50000; seq < 50010; ++seq)
		chiaki_packet_stats_push_seq(&stats, (ChiakiSeqNum16)seq);
	chiaki_packet_stats_push_seq(&stats, 50007);
	failed |= check(&stats, true, 10, 0, "Arbitrary first sequence and duplicate");
	const ChiakiPacketStatsSample latest = chiaki_packet_stats_get_latest(&stats);
	failed |= latest.received != 10 || latest.lost != 0;
	chiaki_packet_stats_push_seq(&stats, 50009);
	chiaki_packet_stats_push_seq(&stats, 50012);
	failed |= check(&stats, false, 1, 2, "Gaps after reporting and old duplicate");
	chiaki_packet_stats_push_seq(&stats, 50010);
	chiaki_packet_stats_push_seq(&stats, 50010);
	chiaki_packet_stats_push_generation(&stats, 8, 3);
	failed |= check(&stats, true, 10, 4, "Late unique packet fills only one gap; FEC totals preserved");
	chiaki_packet_stats_push_seq(&stats, 50011);
	failed |= check(&stats, true, 0, 0, "Late arrivals cannot revise a closed report");

	chiaki_packet_stats_reset(&stats);
	chiaki_packet_stats_push_seq(&stats, UINT16_MAX);
	chiaki_packet_stats_push_seq(&stats, 1);
	failed |= check(&stats, false, 2, 1, "Real gap across wrap");
	chiaki_packet_stats_push_seq(&stats, 0);
	failed |= check(&stats, true, 3, 0, "Reordered wrapped packet closes gap");
	for(unsigned i = 2; i < 2 + 2 * 65536u; ++i)
		chiaki_packet_stats_push_seq(&stats, (ChiakiSeqNum16)i);
	failed |= check(&stats, true, 2 * 65536u, 0, "Slots are reused after each wrap");
	chiaki_packet_stats_reset(&stats);
	ChiakiThread writer;
	if(chiaki_thread_create(&writer, push_packets, &stats) != CHIAKI_ERR_SUCCESS)
		failed = 1;
	else
	{
		uint64_t total_received = 0;
		for(unsigned i = 0; i <= 4096; ++i)
		{
			if(i == 4096 && chiaki_thread_join(&writer, NULL) != CHIAKI_ERR_SUCCESS)
				return 1;
			uint64_t received, lost;
			chiaki_packet_stats_get(&stats, true, &received, &lost);
			total_received += received;
			failed |= lost != 0;
		}
		if(total_received != CONCURRENT_PACKETS)
		{
			fprintf(stderr, "Concurrent rolling reports: received=%" PRIu64 "\n", total_received);
			failed = 1;
		}
	}
	chiaki_packet_stats_fini(&stats);
	return failed;
}
