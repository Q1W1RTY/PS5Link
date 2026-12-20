// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL
#pragma once

#include <array>
#include <cstdint>

// Up to ten 200 ms congestion reports. Weight each packet equally.
class PacketLossWindow
{
public:
	bool append(uint64_t now, uint64_t measured, uint64_t received, uint64_t lost)
	{
		if((!received && !lost) || measured > now || now - measured > 500
			|| (total_ && measured <= last_ms_))
			return false;
		if(total_ && measured - last_ms_ > 500)
			*this = PacketLossWindow{};
		last_ms_ = measured;
		auto &old = reports_[next_];
		total_ -= old.total;
		lost_ -= old.lost;
		old = {received + lost, lost};
		total_ += old.total;
		lost_ += lost;
		next_ = (next_ + 1) % reports_.size();
		return true;
	}

	double ratio() const { return total_ ? static_cast<double>(lost_) / total_ : 0.0; }

private:
	struct Report { uint64_t total, lost; };
	std::array<Report, 10> reports_{};
	unsigned next_ = 0;
	uint64_t last_ms_ = 0, total_ = 0, lost_ = 0;
};
