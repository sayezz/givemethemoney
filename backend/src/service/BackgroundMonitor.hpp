#ifndef BACKGROUND_MONITOR_H
#define BACKGROUND_MONITOR_H

#include "oatpp/core/data/mapping/ObjectMapper.hpp"
#include "PriceAlertService.hpp"
#include "TrailingStopService.hpp"
#include "../utils/QuoteFetcher.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <thread>

// Runs all server-side checks on a fixed interval, independent of any open
// browser: watchlist price alerts and trailing stops. Each round shares one
// QuoteFetcher, so a ticker is quoted only once per round.
//
// MONITOR_INTERVAL_SECONDS: polling interval, default 60, minimum 15.
class BackgroundMonitor {
public:
  BackgroundMonitor(const std::shared_ptr<oatpp::orm::Executor>& executor,
                    const std::shared_ptr<oatpp::data::mapping::ObjectMapper>& objectMapper)
    : m_priceAlerts(executor), m_trailingStops(executor), m_objectMapper(objectMapper) {
    if (const char* env = std::getenv("MONITOR_INTERVAL_SECONDS")) {
      try { m_intervalSeconds = std::max(15, std::stoi(env)); } catch (...) {}
    }
  }

  // Starts the loop on a detached thread; the monitor must outlive it
  // (it is owned by main() for the lifetime of the process).
  void start() {
    std::cout << "Background monitor (price alerts, trailing stops) running every "
              << m_intervalSeconds << "s." << std::endl;
    std::thread([this] {
      for (;;) {
        QuoteFetcher quotes(m_objectMapper);
        run("Trailing stop", [&] { m_trailingStops.checkOnce(quotes); });
        run("Price alert", [&] { m_priceAlerts.checkOnce(quotes); });
        std::this_thread::sleep_for(std::chrono::seconds(m_intervalSeconds));
      }
    }).detach();
  }

private:
  template <class Fn>
  static void run(const char* what, Fn fn) {
    try {
      fn();
    } catch (const std::exception& e) {
      std::cerr << what << " check failed: " << e.what() << std::endl;
    } catch (...) {
      std::cerr << what << " check failed: unknown error" << std::endl;
    }
  }

  PriceAlertService m_priceAlerts;
  TrailingStopService m_trailingStops;
  std::shared_ptr<oatpp::data::mapping::ObjectMapper> m_objectMapper;
  int m_intervalSeconds = 60;
};

#endif // BACKGROUND_MONITOR_H
