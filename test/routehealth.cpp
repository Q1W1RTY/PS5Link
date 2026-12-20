// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL
#include <routehealth.h>
#include <packetlosswindow.h>

#include <cstdio>

int main()
{
    const auto expect = [](bool condition, const char *description) {
        if(!condition)
            std::fprintf(stderr, "FAIL: %s\n", description);
        return condition;
    };

    bool ok = true;

    {
        PacketLossWindow window;
        ok &= expect(window.append(200, 200, 1, 1) && window.append(400, 400, 998, 0)
            && window.ratio() == 0.001, "Weight by packet count, not the number of reports.");
        ok &= expect(!window.append(500, 400, 998, 0) && !window.append(600, 600, 0, 0)
            && !window.append(1200, 650, 1, 1), "Ignore duplicate, empty and stale reports.");
        for(unsigned t = 600; t <= 2200; t += 200)
            window.append(t, t, 100, 0);
        ok &= expect(window.ratio() == 0, "Evict the oldest of eleven reports.");
        ok &= expect(window.append(3000, 3000, 3, 1) && window.ratio() == 0.25,
            "Restart the window after a reporting gap.");
    }

    {
        StartupRouteHealthMonitor mon;
        for(uint64_t t = 0; t <= 12000; t += 200)
            mon.evaluate({t, t < 8000 ? 0.02 : 0.0, 0, 1024 + t});
        ok &= expect(mon.verdict() == RouteHealthVerdict::Inconclusive && !mon.shouldSavePort(),
            "One clean reading after prolonged moderate loss must not save the port.");
    }

    // 1. Clean session: 0% loss, 0 FEC -> Healthy + save port at 8s.
    {
        StartupRouteHealthMonitor mon;
        // Before video arrives, verdict stays Pending regardless of time.
        for(uint64_t t = 0; t <= 10000; t += 200)
            ok &= expect(mon.evaluate({t, 0.0, 0, 0}) == RouteHealthVerdict::Pending,
                "No video bytes must keep monitor pending.");

        uint64_t t = 10000;
        for(; t < 18000; t += 200)
            ok &= expect(mon.evaluate({t, 0.0, 0, 1024 + t}) == RouteHealthVerdict::Pending,
                "Clean stream must stay pending until healthy_confirm_ms.");

        ok &= expect(mon.evaluate({18000, 0.0, 0, 500000}) == RouteHealthVerdict::Healthy,
            "Clean stream must confirm Healthy at 8s.");
        ok &= expect(mon.shouldSavePort(), "Clean stream must save sticky UDP port.");
    }

    // 2. Degraded ECMP session (~5% loss + steady FEC recoveries) -> Degraded at 3.5s.
    {
        StartupRouteHealthMonitor mon;
        RouteHealthVerdict last = RouteHealthVerdict::Pending;
        uint64_t degraded_at = 0;
        for(uint64_t t = 1000; t <= 8000; t += 200)
        {
            const uint64_t fec = ((t - 1000) / 200) * 3; // ~15 FEC frames/sec
            last = mon.evaluate({t, 0.054, fec, 10000 + t * 10});
            if(last == RouteHealthVerdict::Degraded)
            {
                degraded_at = t - 1000;
                break;
            }
        }
        ok &= expect(last == RouteHealthVerdict::Degraded,
            "Uniform 5.4% ECMP loss with steady FEC must trigger Degraded.");
        ok &= expect(degraded_at >= 3500 && degraded_at <= 4000,
            "Degraded verdict must trigger right after min_degraded_ms.");
        ok &= expect(!mon.shouldSavePort(), "Degraded route must never save port.");
    }

    // 3. Severe loss even without FEC recovery -> Degraded at 5s.
    {
        StartupRouteHealthMonitor mon;
        RouteHealthVerdict last = RouteHealthVerdict::Pending;
        uint64_t degraded_at = 0;
        for(uint64_t t = 2000; t <= 9000; t += 200)
        {
            last = mon.evaluate({t, 0.06, 0, 50000 + t});
            if(last == RouteHealthVerdict::Degraded)
            {
                degraded_at = t - 2000;
                break;
            }
        }
        ok &= expect(last == RouteHealthVerdict::Degraded,
            "Severe sustained loss without FEC recovery must trigger Degraded.");
        ok &= expect(degraded_at >= 5000 && degraded_at <= 5200,
            "Severe loss verdict must trigger at severe_degraded_ms.");
    }

    // 4. Clean session with one isolated transient spike -> never Degraded, does not save port if borderline.
    {
        StartupRouteHealthMonitor mon;
        RouteHealthVerdict last = RouteHealthVerdict::Pending;
        for(uint64_t t = 0; t <= 12200; t += 200)
        {
            const double loss = (t == 1200 || t == 1400) ? 0.03 : 0.0;
            const uint64_t fec = (t >= 1200) ? 2 : 0;
            last = mon.evaluate({t, loss, fec, 10000 + t});
            ok &= expect(last != RouteHealthVerdict::Degraded,
                "Isolated brief startup spike must not trigger Degraded.");
        }
        ok &= expect(last == RouteHealthVerdict::Inconclusive,
            "Borderline stream must stop evaluating at max_eval_ms.");
        ok &= expect(!mon.shouldSavePort(),
            "Stream with startup loss spikes must not overwrite sticky port.");
    }

    // 5. Reset clears prior verdict cleanly.
    {
        StartupRouteHealthMonitor mon;
        for(uint64_t t = 0; t <= 5000; t += 200)
            mon.evaluate({t, 0.055, (t / 200) * 4, 5000 + t});
        ok &= expect(mon.verdict() == RouteHealthVerdict::Degraded, "Pre-reset must be Degraded.");
        mon.reset();
        ok &= expect(mon.verdict() == RouteHealthVerdict::Pending, "Post-reset must be Pending.");
        ok &= expect(mon.evaluate({1000, 0.0, 0, 1000}) == RouteHealthVerdict::Pending,
            "Fresh evaluation after reset starts cleanly.");
    }

    // A 400 ms burst with FEC must not trigger a later reconnect after recovery.
    {
        StartupRouteHealthMonitor mon;
        for(uint64_t t = 0; t <= 12000; t += 200)
        {
            const bool burst = t == 3200 || t == 3400;
            const auto verdict = mon.evaluate({t, burst ? 0.06 : 0.0, t >= 3200 ? 20u : 0u, 1024 + t});
            ok &= expect(verdict != RouteHealthVerdict::Degraded, "Recovered burst must not reroll.");
        }
        ok &= expect(mon.verdict() == RouteHealthVerdict::Inconclusive, "Recovered burst must stop at deadline.");
    }

    // Audio/loss measurements alone are not evidence of healthy video.
    {
        StartupRouteHealthMonitor mon;
        for(uint64_t t = 0; t <= 12000; t += 200)
        {
            const auto verdict = mon.evaluate({t, 0.0, 0, 1024});
            ok &= expect(verdict != RouteHealthVerdict::Healthy, "Frozen video must not be marked healthy.");
        }
        ok &= expect(!mon.shouldSavePort(), "Frozen video must not save the port.");
    }

    // Deliver several high-loss readings, then resume after the cutoff.
    {
        StartupRouteHealthMonitor mon;
        for(uint64_t t = 0; t < 3400; t += 200)
            mon.evaluate({t, 0.06, t / 50, 1024 + t});
        ok &= expect(mon.evaluate({15000, 0.06, 400, 16024}) == RouteHealthVerdict::Inconclusive,
            "The deadline must win over the degraded condition.");
    }

    // One congestion measurement must not count as many GUI timer ticks.
    {
        StartupRouteHealthMonitor mon;
        for(uint64_t t = 0; t <= 6000; t += 200)
            ok &= expect(mon.evaluate({t, 0.06, t / 50, 1024 + t, t % 1000 == 0}) == RouteHealthVerdict::Pending,
                "Sparse measurements cannot accumulate a sustained-loss streak.");
    }

    // An isolated video burst after a stall must not immediately save the port.
    {
        StartupRouteHealthMonitor mon;
        for(uint64_t t = 0; t <= 8600; t += 200)
        {
            const uint64_t bytes = t >= 8400 ? 20000 + t : 1024 + (t < 2000 ? t : 2000);
            ok &= expect(mon.evaluate({t, 0.0, 0, bytes}) == RouteHealthVerdict::Pending,
                "A video stall must restart the healthy confirmation interval.");
        }
    }

    return ok ? 0 : 1;
}
