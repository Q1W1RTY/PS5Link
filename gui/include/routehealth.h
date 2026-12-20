// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL
#pragma once

#include <cstdint>

enum class RouteHealthVerdict
{
	Pending = 0,
	Healthy = 1,
	Degraded = 2,
	Inconclusive = 3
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

	// Allow one missed 200 ms poll, but don't join measurements across a pause.
	uint64_t max_sample_gap_ms = 500;

	uint32_t max_auto_rerolls = 3;
};

struct RouteHealthSample
{
	uint64_t now_ms = 0;
	double packet_loss = 0.0;
	uint64_t fec_recovered_frames = 0;
	uint64_t assembled_video_bytes = 0;
	bool fresh_loss_sample = true;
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
		*this = StartupRouteHealthMonitor(policy_);
	}

	RouteHealthVerdict evaluate(const RouteHealthSample &sample)
	{
		if(verdict_ != RouteHealthVerdict::Pending)
			return verdict_;

		if(!started_)
		{
			if(!sample.assembled_video_bytes)
				return verdict_;
			started_ = true;
			stream_start_ms_ = sample.now_ms;
			video_run_start_ms_ = sample.now_ms;
			last_video_ms_ = sample.now_ms;
			start_fec_frames_ = sample.fec_recovered_frames;
		}
		if(sample.now_ms < stream_start_ms_ || sample.now_ms < last_video_ms_)
			return verdict_;

		const uint64_t elapsed_ms = sample.now_ms - stream_start_ms_;
		// Expire before looking at loss: a delayed timer can't reroll mid-game.
		if(elapsed_ms >= policy_.max_eval_ms)
			return verdict_ = RouteHealthVerdict::Inconclusive;

		const bool video_advanced = sample.assembled_video_bytes > last_video_bytes_;
		const bool video_gap = sample.now_ms - last_video_ms_ > policy_.max_sample_gap_ms;
		if(video_gap || sample.assembled_video_bytes < last_video_bytes_)
		{
			video_run_start_ms_ = sample.now_ms;
			high_loss_ticks_ = severe_loss_ticks_ = 0;
		}
		if(video_advanced)
			last_video_ms_ = sample.now_ms;
		last_video_bytes_ = sample.assembled_video_bytes;
		if(have_loss_sample_ && sample.now_ms < last_loss_ms_)
			return verdict_;
		if(have_loss_sample_ && sample.now_ms - last_loss_ms_ > policy_.max_sample_gap_ms)
		{
			high_loss_ticks_ = severe_loss_ticks_ = 0;
			loss_run_start_ms_ = sample.now_ms;
			have_loss_sample_ = false;
		}
		if(!sample.fresh_loss_sample)
			return verdict_;
		if(!have_loss_sample_)
			loss_run_start_ms_ = sample.now_ms;
		have_loss_sample_ = true;
		last_loss_ms_ = sample.now_ms;

		last_loss_ = sample.packet_loss;
		if(sample.packet_loss >= policy_.healthy_loss_max)
			loss_run_start_ms_ = sample.now_ms;
		last_fec_delta_ = sample.fec_recovered_frames >= start_fec_frames_
			? sample.fec_recovered_frames - start_fec_frames_ : 0;
		if(sample.packet_loss > peak_loss_)
			peak_loss_ = sample.packet_loss;
		if(sample.packet_loss >= policy_.degraded_loss_threshold)
		{
			saw_high_loss_ = true;
			if(!high_loss_ticks_)
				streak_fec_start_ = sample.fec_recovered_frames;
			++high_loss_ticks_;
		}
		else
			high_loss_ticks_ = 0;
		if(sample.packet_loss >= policy_.severe_loss_threshold)
			++severe_loss_ticks_;
		else
			severe_loss_ticks_ = 0;

		if(!video_advanced)
			return verdict_;

		const uint64_t streak_fec = sample.fec_recovered_frames >= streak_fec_start_
			? sample.fec_recovered_frames - streak_fec_start_ : 0;
		if(elapsed_ms >= policy_.min_degraded_ms
			&& high_loss_ticks_ >= policy_.degraded_high_loss_ticks
			&& streak_fec >= policy_.degraded_fec_frames)
			return verdict_ = RouteHealthVerdict::Degraded;

		if(elapsed_ms >= policy_.severe_degraded_ms
			&& severe_loss_ticks_ >= policy_.severe_high_loss_ticks)
			return verdict_ = RouteHealthVerdict::Degraded;

		if(sample.now_ms - video_run_start_ms_ >= policy_.healthy_confirm_ms
			&& sample.now_ms - loss_run_start_ms_ >= policy_.healthy_confirm_ms
			&& sample.packet_loss < policy_.healthy_loss_max
			&& last_fec_delta_ <= policy_.healthy_fec_max
			&& !saw_high_loss_)
		{
			should_save_port_ = true;
			return verdict_ = RouteHealthVerdict::Healthy;
		}
		return verdict_;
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
	uint64_t streak_fec_start_ = 0;
	uint64_t last_video_bytes_ = 0;
	uint64_t last_video_ms_ = 0;
	uint64_t video_run_start_ms_ = 0;
	uint64_t last_loss_ms_ = 0;
	uint64_t loss_run_start_ms_ = 0;
	bool have_loss_sample_ = false;
	bool saw_high_loss_ = false;
	uint32_t high_loss_ticks_ = 0;
	uint32_t severe_loss_ticks_ = 0;
	double peak_loss_ = 0.0;
	double last_loss_ = 0.0;
	uint64_t last_fec_delta_ = 0;
	RouteHealthVerdict verdict_ = RouteHealthVerdict::Pending;
	bool should_save_port_ = false;
};
