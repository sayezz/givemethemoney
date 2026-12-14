#ifndef TRAILING_STOP_SERVICE_H
#define TRAILING_STOP_SERVICE_H

#include "../dto/DTOs.hpp"
#include "../repository/PositionRepository.hpp"
#include "../utils/EmailUtils.hpp"
#include "../utils/QuoteFetcher.hpp"

#include <algorithm>
#include <cstdio>
#include <iostream>
#include <memory>
#include <optional>
#include <string>

// Server-side trailing-stop monitoring (all prices in EUR):
//  1. Activation email (once): the price reached the net +1 % mark, so a
//     trailing stop can now be set without risking a loss.
//  2. High-water mark: while a stop runs, highest_price follows the price up.
//  3. Stop-hit email (once per arming): the price fell to the running stop,
//     i.e. max(high * (1 - drop), net +1 % price), once the high has reached
//     the activation level for that drop. Same rule as the dashboard
//     (frontend/src/utils/portfolio.ts).
// Emails go to the position owner's login email.
class TrailingStopService {
public:
  explicit TrailingStopService(const std::shared_ptr<oatpp::orm::Executor>& executor)
    : m_repo(std::make_shared<PositionRepository>(executor)) {}

  void checkOnce(QuoteFetcher& quotes) {
    auto result = m_repo->findMonitored();
    if (!result->isSuccess()) {
      std::cerr << "Trailing stop: failed to load positions: " << *result->getErrorMessage() << std::endl;
      return;
    }
    auto rows = result->fetch<oatpp::Vector<oatpp::Object<MonitoredPositionRow>>>();
    for (const auto& pos : *rows) {
      if (pos && pos->ticker) checkPosition(pos, quotes);
    }
  }

private:
  static double val(const oatpp::Float64& v, double def = 0.0) { return v ? *v : def; }
  static bool flag(const oatpp::Boolean& v) { return v && *v; }

  // Price at which selling yields +1 % net after fees and tax (EUR).
  static std::optional<double> minProfitPrice(const oatpp::Object<MonitoredPositionRow>& p) {
    const double acq = val(p->purchase_cost) + val(p->purchase_fee);
    const double sellPct = val(p->sell_fee_percent) / 100.0;
    const double tax = val(p->tax_rate, 26.375) / 100.0;
    const double denom = val(p->quantity) * (1.0 - sellPct);
    if (denom <= 0.0 || tax >= 1.0) return std::nullopt;
    return (acq * (1.0 + 0.01 - tax) / (1.0 - tax) + val(p->sell_fee_fixed)) / denom;
  }

  void checkPosition(const oatpp::Object<MonitoredPositionRow>& pos, QuoteFetcher& quotes) {
    auto q = quotes.quote(*pos->ticker);
    if (!q) return;
    auto priceOpt = quotes.priceInEur(*q);
    auto minPriceOpt = minProfitPrice(pos);
    if (!priceOpt || !minPriceOpt) return;
    const double price = *priceOpt;
    const double minPrice = *minPriceOpt;

    // 1. Activation email.
    if (!flag(pos->ts_notification_sent) && price >= minPrice) {
      claimAndSend(pos, true, [&] { return sendActivationEmail(pos, price, minPrice); });
    }

    if (!flag(pos->trailing_stop_active)) return;
    const double drop = val(pos->trailing_stop_percent);
    if (drop <= 0.0 || drop >= 1.0) return;

    // 2. Ratchet the high.
    double high = std::max(val(pos->highest_price), price);
    if (high > val(pos->highest_price)) m_repo->raiseHighestPrice(pos->id, oatpp::Float64(high));

    // 3. Stop hit?
    if (flag(pos->ts_stop_hit_sent)) return;
    const double activation = minPrice / (1.0 - drop);
    if (high < activation) return;                       // stop not live yet
    const double stop = std::max(high * (1.0 - drop), minPrice);
    if (price > stop) return;
    claimAndSend(pos, false, [&] { return sendStopHitEmail(pos, price, stop, high, drop); });
  }

  template <class SendFn>
  void claimAndSend(const oatpp::Object<MonitoredPositionRow>& pos, bool activation, SendFn send) {
    auto claim = activation ? m_repo->claimActivationNotification(pos->id)
                            : m_repo->claimStopHitNotification(pos->id);
    if (!claim->isSuccess() || claim->fetch<oatpp::Vector<oatpp::Object<IdRowDto>>>()->empty()) return;

    const char* what = activation ? "TS activation" : "TS stop hit";
    std::string err = send();
    if (err.empty()) {
      std::cout << what << " email sent for " << *pos->ticker << std::endl;
    } else if (err == EmailUtils::kNotConfigured) {
      std::cerr << what << " for " << *pos->ticker << " reached, but SMTP is not configured." << std::endl;
    } else {
      std::cerr << what << " email for " << *pos->ticker << " failed (" << err << "), will retry." << std::endl;
      if (activation) m_repo->releaseActivationNotification(pos->id);
      else m_repo->releaseStopHitNotification(pos->id);
    }
  }

  static std::string fmt(double v) {
    char buf[32];
    snprintf(buf, sizeof(buf), "%.2f", v);
    return buf;
  }

  static std::string label(const oatpp::Object<MonitoredPositionRow>& pos) {
    std::string ticker = *pos->ticker;
    std::string name = pos->name ? std::string(*pos->name) : ticker;
    return ticker + " (" + name + ")";
  }

  std::string sendActivationEmail(const oatpp::Object<MonitoredPositionRow>& pos, double price, double minPrice) {
    auto at = [&](double drop) { return fmt(minPrice / (1.0 - drop)); };
    std::string body =
      "Hallo,\n\n"
      "der Trailing Stop fuer " + label(pos) + " wurde erreicht!\n\n"
      "Aktueller Kurs:       " + fmt(price) + " EUR\n"
      "TS-Aktivierung ab:    " + fmt(minPrice) + " EUR\n\n"
      "Erforderlicher Kurs je Trailing-Stop-Abstand\n"
      "(damit der Stop mindestens +1% netto absichert):\n"
      "   8%  ab: " + at(0.08) + " EUR\n"
      "  10%  ab: " + at(0.10) + " EUR\n"
      "  12%  ab: " + at(0.12) + " EUR\n"
      "  15%  ab: " + at(0.15) + " EUR\n\n"
      "Bitte Trailing Stop jetzt setzen!\n\n"
      "-- GiveMeTheMoney\n";
    std::string subject = "Trailing Stop erreicht: " + std::string(*pos->ticker) + " bei " + fmt(price) + " EUR";
    return EmailUtils::sendConfigured(pos->email ? std::string(*pos->email) : "", subject, body);
  }

  std::string sendStopHitEmail(const oatpp::Object<MonitoredPositionRow>& pos,
                               double price, double stop, double high, double drop) {
    char pct[16];
    snprintf(pct, sizeof(pct), "%g%%", drop * 100.0);
    std::string body =
      "Hallo,\n\n"
      "der Kurs von " + label(pos) + " ist auf deinen Trailing Stop gefallen.\n\n"
      "Aktueller Kurs:   " + fmt(price) + " EUR\n"
      "Stop-Kurs:        " + fmt(stop) + " EUR\n"
      "Hoch seit Stop:   " + fmt(high) + " EUR\n"
      "Abstand:          " + pct + "\n\n"
      "Bitte Position pruefen bzw. verkaufen.\n"
      "(Erneut benachrichtigt wird erst, wenn der Trailing Stop in der App\n"
      "neu gesetzt oder geaendert wird.)\n\n"
      "-- GiveMeTheMoney\n";
    std::string subject = "Trailing Stop ausgeloest: " + std::string(*pos->ticker) + " bei " + fmt(price) +
                          " EUR (Stop " + fmt(stop) + " EUR)";
    return EmailUtils::sendConfigured(pos->email ? std::string(*pos->email) : "", subject, body);
  }

  std::shared_ptr<PositionRepository> m_repo;
};

#endif // TRAILING_STOP_SERVICE_H
