// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <chiaki/packetstats.h>
#include <chiaki/time.h>
#include <string.h>

static void reset_window(ChiakiPacketStats *stats)
{
	stats->gen_received = 0;
	stats->gen_lost = 0;
	stats->seq_expected = 0;
	stats->seq_received = 0;
}

static void reset_all(ChiakiPacketStats *stats)
{
	reset_window(stats);
	stats->seq_max = 0;
	stats->seq_initialized = false;
	memset(stats->seq_seen, 0, sizeof(stats->seq_seen));
	stats->latest_sample = (ChiakiPacketStatsSample){0};
}

CHIAKI_EXPORT ChiakiErrorCode chiaki_packet_stats_init(ChiakiPacketStats *stats)
{
	ChiakiErrorCode err = chiaki_mutex_init(&stats->mutex, false);
	if(err == CHIAKI_ERR_SUCCESS)
		reset_all(stats);
	return err;
}

CHIAKI_EXPORT void chiaki_packet_stats_fini(ChiakiPacketStats *stats)
{
	chiaki_mutex_fini(&stats->mutex);
}

CHIAKI_EXPORT void chiaki_packet_stats_reset(ChiakiPacketStats *stats)
{
	chiaki_mutex_lock(&stats->mutex);
	reset_all(stats);
	chiaki_mutex_unlock(&stats->mutex);
}

CHIAKI_EXPORT void chiaki_packet_stats_push_generation(ChiakiPacketStats *stats, uint64_t received, uint64_t lost)
{
	chiaki_mutex_lock(&stats->mutex);
	stats->gen_received += received;
	stats->gen_lost += lost;
	chiaki_mutex_unlock(&stats->mutex);
}

static uint8_t seq_bit(ChiakiSeqNum16 seq)
{
	return (uint8_t)(1u << (seq & 7));
}

CHIAKI_EXPORT void chiaki_packet_stats_push_seq(ChiakiPacketStats *stats, ChiakiSeqNum16 seq_num)
{
	chiaki_mutex_lock(&stats->mutex);
	if(!stats->seq_initialized)
	{
		// The first packet establishes the baseline; there is no evidence before it.
		stats->seq_initialized = true;
		stats->seq_max = seq_num;
		stats->seq_expected = 1;
	}
	else if(chiaki_seq_num_16_gt(seq_num, stats->seq_max))
	{
		const uint16_t forward = (uint16_t)(seq_num - stats->seq_max);
		for(uint16_t step = 1; step <= forward; ++step)
		{
			const ChiakiSeqNum16 slot = (ChiakiSeqNum16)(stats->seq_max + step);
			stats->seq_seen[slot >> 3] &= (uint8_t)~seq_bit(slot);
		}
		stats->seq_max = seq_num;
		stats->seq_expected += forward;
	}
	else
	{
		const uint16_t behind = (uint16_t)(stats->seq_max - seq_num);
		// A packet from a closed reporting window cannot change its totals.
		if(behind >= 0x8000 || behind >= stats->seq_expected)
			goto done;
	}

	uint8_t *seen = &stats->seq_seen[seq_num >> 3];
	const uint8_t bit = seq_bit(seq_num);
	if(!(*seen & bit))
	{
		*seen |= bit;
		stats->seq_received++;
	}
done:
	chiaki_mutex_unlock(&stats->mutex);
}

CHIAKI_EXPORT ChiakiPacketStatsSample chiaki_packet_stats_get_latest(ChiakiPacketStats *stats)
{
	chiaki_mutex_lock(&stats->mutex);
	const ChiakiPacketStatsSample sample = stats->latest_sample;
	chiaki_mutex_unlock(&stats->mutex);
	return sample;
}

CHIAKI_EXPORT void chiaki_packet_stats_get(ChiakiPacketStats *stats, bool reset, uint64_t *received, uint64_t *lost)
{
	chiaki_mutex_lock(&stats->mutex);
	*received = stats->gen_received + stats->seq_received;
	*lost = stats->gen_lost + (stats->seq_expected - stats->seq_received);
	if(reset)
	{
		stats->latest_sample = (ChiakiPacketStatsSample){*received, *lost, chiaki_time_now_monotonic_ms()};
		reset_window(stats);
	}
	chiaki_mutex_unlock(&stats->mutex);
}
