// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL
#pragma once

#include <cstdint>

enum class RouteHealthVerdict
{
	Pending = 0,
	Healthy = 1,
	Degraded = 2
};

struct RouteHealthPolicy
{
	// Minimum active video playback duration before declaring a degraded ECMP/transit route.
	uint64_t min_degraded_ms = 3500;
	// Fallback duration for severe uniform loss even if FEC could not recover many frames.
	uint64_t severe_degraded_ms = 5000;
	// Duration after which a clean route is confirmed and its local UDP port can be saved.
	uint64_t healthy_confirm_ms = 8000;
	// Upper bound on startup evaluation so mid-game transient hiccups never trigger a reroll.
	uint64_t max_eval_ms = 12000;

	double degraded_loss_threshold = 0.025; // 2.5%
	double severe_loss_threshold = 0.035;   // 3.5%
	double healthy_loss_max = 0.015;        // 1.5%

	uint64_t degraded_fec_frames = 12;
	uint64_t healthy_fec_max = 6;

	uint32_t degraded_high_loss_ticks = 8;
	uint32_t severe_high_loss_ticks = 12;

	uint32_t max_auto_rerolls = 3;
};

struct RouteHealthSample
{
	uint64_t now_ms = 0;
	double packet_loss = 0.0;
	uint64_t fec_recovered_frames = 0;
	uint64_t assembled_video_bytes = 0;
};

class StartupRouteHealthMonitor
{
public:
	explicit StartupRouteHealthMonitor(RouteHealthPolicy policy = {})
		: policy_(policy)
	{
	}

	void reset()
	{
		started_ = false;
		stream_start_ms_ = 0;
		start_fec_frames_ = 0;
		high_loss_ticks_ = 0;
		severe_loss_ticks_ = 0;
		peak_loss_ = 0.0;
		last_loss_ = 0.0;
		last_fec_delta_ = 0;
		verdict_ = RouteHealthVerdict::Pending;
		should_save_port_ = false;
	}

	RouteHealthVerdict evaluate(const RouteHealthSample &sample)
	{
		if(verdict_ != RouteHealthVerdict::Pending)
			return verdict_;

		if(sample.assembled_video_bytes == 0)
			return RouteHealthVerdict::Pending;

		if(!started_)
		{
			started_ = true;
			stream_start_ms_ = sample.now_ms;
			start_fec_frames_ = sample.fec_recovered_frames;
		}

		const uint64_t elapsed_ms = sample.now_ms >= stream_start_ms_
			? (sample.now_ms - stream_start_ms_)
			: 0;
		const uint64_t fec_delta = sample.fec_recovered_frames >= start_fec_frames_
			? (sample.fec_recovered_frames - start_fec_frames_)
			: 0;

		last_loss_ = sample.packet_loss;
		last_fec_delta_ = fec_delta;
		if(sample.packet_loss > peak_loss_)
			peak_loss_ = sample.packet_loss;

		if(sample.packet_loss >= policy_.degraded_loss_threshold)
			high_loss_ticks_++;
		if(sample.packet_loss >= policy_.severe_loss_threshold)
			severe_loss_ticks_++;

		// Uniform ECMP/LAG/shaper packet loss produces steady FEC recoveries plus sustained loss.
		if(elapsed_ms >= policy_.min_degraded_ms
			&& fec_delta >= policy_.degraded_fec_frames
			&& (sample.packet_loss >= policy_.degraded_loss_threshold
				|| high_loss_ticks_ >= policy_.degraded_high_loss_ticks))
		{
			verdict_ = RouteHealthVerdict::Degraded;
			should_save_port_ = false;
			return verdict_;
		}

		// Severe sustained loss even if FEC failed instead of recovering.
		if(elapsed_ms >= policy_.severe_degraded_ms
			&& sample.packet_loss >= policy_.severe_loss_threshold
			&& severe_loss_ticks_ >= policy_.severe_high_loss_ticks)
		{
			verdict_ = RouteHealthVerdict::Degraded;
			should_save_port_ = false;
			return verdict_;
		}

		if(elapsed_ms >= policy_.healthy_confirm_ms)
		{
			if(sample.packet_loss < policy_.healthy_loss_max
				&& fec_delta <= policy_.healthy_fec_max
				&& high_loss_ticks_ == 0)
			{
				verdict_ = RouteHealthVerdict::Healthy;
				should_save_port_ = true;
				return verdict_;
			}

			if(elapsed_ms >= policy_.max_eval_ms)
			{
				// Ambiguous route: stop monitoring so we never interrupt gameplay,
				// but do not persist this port as a known-clean sticky port.
				verdict_ = RouteHealthVerdict::Healthy;
				should_save_port_ = false;
				return verdict_;
			}
		}

		return RouteHealthVerdict::Pending;
	}

	RouteHealthVerdict verdict() const { return verdict_; }
	bool shouldSavePort() const { return should_save_port_; }
	double lastLoss() const { return last_loss_; }
	double peakLoss() const { return peak_loss_; }
	uint64_t fecDelta() const { return last_fec_delta_; }
	const RouteHealthPolicy &policy() const { return policy_; }

private:
	RouteHealthPolicy policy_;
	bool started_ = false;
	uint64_t stream_start_ms_ = 0;
	uint64_t start_fec_frames_ = 0;
	uint32_t high_loss_ticks_ = 0;
	uint32_t severe_loss_ticks_ = 0;
	double peak_loss_ = 0.0;
	double last_loss_ = 0.0;
	uint64_t last_fec_delta_ = 0;
	RouteHealthVerdict verdict_ = RouteHealthVerdict::Pending;
	bool should_save_port_ = false;
};
