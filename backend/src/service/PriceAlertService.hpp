#ifndef PRICE_ALERT_SERVICE_H
#define PRICE_ALERT_SERVICE_H

#include "../dto/DTOs.hpp"
#include "../repository/WatchlistRepository.hpp"
#include "../utils/EmailUtils.hpp"
#include "../utils/QuoteFetcher.hpp"

#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>

// Checks every armed watchlist price alert against the live quote (native
// currency) and sends one email per alert when its target is reached.
// Recipient: ALERT_EMAIL, falling back to the owner's login email.
class PriceAlertService {
public:
  explicit PriceAlertService(const std::shared_ptr<oatpp::orm::Executor>& executor)
    : m_repo(std::make_shared<WatchlistRepository>(executor)) {}

  void checkOnce(QuoteFetcher& quotes) {
    auto result = m_repo->findArmedAlerts();
    if (!result->isSuccess()) {
      std::cerr << "Price alert: failed to load alerts: " << *result->getErrorMessage() << std::endl;
      return;
    }
    auto alerts = result->fetch<oatpp::Vector<oatpp::Object<ArmedAlertRow>>>();

    for (const auto& alert : *alerts) {
      if (!alert || !alert->ticker || !alert->alert_price) continue;
      const std::string ticker = *alert->ticker;
      auto quote = quotes.quote(ticker);
      if (!quote) continue;

      m_repo->updateLastPrice(alert->id, oatpp::Float64(quote->price), oatpp::String(quote->currency.c_str()));

      const double target = *alert->alert_price;
      const bool below = alert->alert_direction && *alert->alert_direction == "below";
      const bool reached = below ? quote->price <= target : quote->price >= target;
      if (!reached) continue;

      // Claim atomically so the alert fires only once.
      auto claim = m_repo->markTriggered(alert->id, oatpp::Float64(quote->price));
      if (!claim->isSuccess() || claim->fetch<oatpp::Vector<oatpp::Object<IdRowDto>>>()->empty()) continue;

      std::string err = sendAlertEmail(alert, *quote, below);
      if (err.empty()) {
        std::cout << "Price alert sent for " << ticker << " at " << quote->price << std::endl;
      } else if (err == EmailUtils::kNotConfigured) {
        // Nothing to retry against: keep it triggered so it's visible in the UI.
        std::cerr << "Price alert for " << ticker << " reached, but SMTP is not configured." << std::endl;
      } else {
        std::cerr << "Price alert email for " << ticker << " failed (" << err << "), will retry." << std::endl;
        m_repo->unmarkTriggered(alert->id);
      }
    }
  }

private:
  std::string sendAlertEmail(const oatpp::Object<ArmedAlertRow>& alert, const QuoteFetcher::Quote& quote, bool below) {
    const char* alertEmail = std::getenv("ALERT_EMAIL");
    std::string to = alertEmail && *alertEmail ? std::string(alertEmail)
                   : (alert->email ? std::string(*alert->email) : std::string());

    const std::string ticker = *alert->ticker;
    const std::string name = alert->name ? std::string(*alert->name) : ticker;
    const std::string& cur = quote.currency;

    char priceBuf[32], targetBuf[32];
    snprintf(priceBuf, sizeof(priceBuf), "%.2f", quote.price);
    snprintf(targetBuf, sizeof(targetBuf), "%.2f", *alert->alert_price);

    std::string subject = "Preisalarm: " + ticker + " " + (below ? "unter " : "ueber ") +
                          targetBuf + " " + cur + " (aktuell " + priceBuf + " " + cur + ")";
    std::string body =
      "Hallo,\n\n"
      "der Preisalarm fuer " + name + " (" + ticker + ") wurde ausgeloest.\n\n"
      "Alarm:          " + (below ? "faellt auf/unter " : "steigt auf/ueber ") + targetBuf + " " + cur + "\n"
      "Aktueller Kurs: " + priceBuf + " " + cur + "\n\n"
      "Der Alarm ist jetzt deaktiviert. Zum erneuten Scharfschalten in der\n"
      "Watchlist einfach den Alarm neu setzen.\n\n"
      "-- GiveMeTheMoney\n";

    return EmailUtils::sendConfigured(to, subject, body);
  }

  std::shared_ptr<WatchlistRepository> m_repo;
};

#endif // PRICE_ALERT_SERVICE_H
