#ifndef QUOTE_FETCHER_H
#define QUOTE_FETCHER_H

#include "oatpp/core/data/mapping/ObjectMapper.hpp"
#include "../dto/DTOs.hpp"
#include "HttpClient.hpp"

#include <curl/curl.h>

#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>

// Live quotes for the background jobs (always Yahoo: no daily request quota).
// One instance per check round: quotes and FX rates are memoized for the round,
// so each ticker / currency is fetched at most once.
class QuoteFetcher {
public:
  struct Quote {
    double price;          // native currency (GBp/GBX normalized to GBP)
    std::string currency;
  };

  explicit QuoteFetcher(const std::shared_ptr<oatpp::data::mapping::ObjectMapper>& objectMapper)
    : m_objectMapper(objectMapper) {}

  std::optional<Quote> quote(const std::string& ticker) {
    auto it = m_quotes.find(ticker);
    if (it != m_quotes.end()) return it->second;
    return m_quotes[ticker] = fetch(ticker);
  }

  // Price converted to EUR (positions are kept in EUR).
  std::optional<double> priceInEur(const Quote& q) {
    if (q.currency == "EUR") return q.price;
    auto it = m_fx.find(q.currency);
    if (it == m_fx.end()) {
      // EUR{cur}=X = units of `cur` per 1 EUR.
      auto fx = fetch("EUR" + q.currency + "=X");
      it = m_fx.emplace(q.currency, fx && fx->price > 0 ? std::optional<double>(fx->price) : std::nullopt).first;
    }
    if (!it->second) return std::nullopt;
    return q.price / *it->second;
  }

private:
  std::optional<Quote> fetch(const std::string& symbol) {
    try {
      std::string url = "https://query1.finance.yahoo.com/v8/finance/chart/" + urlEncode(symbol) + "?interval=1d&range=1d";
      auto parsed = m_objectMapper->readFromString<oatpp::Object<YahooChartResponseDto>>(HttpClient::get(url));
      if (!parsed || !parsed->chart || !parsed->chart->result || parsed->chart->result->empty()) return std::nullopt;
      auto meta = (*parsed->chart->result)[0]->meta;
      if (!meta || !meta->regularMarketPrice) return std::nullopt;
      Quote q{*meta->regularMarketPrice, meta->currency ? std::string(*meta->currency) : std::string("EUR")};
      if (q.currency == "GBp" || q.currency == "GBX") { q.price /= 100.0; q.currency = "GBP"; }
      return q;
    } catch (const std::exception& e) {
      std::cerr << "Quote for " << symbol << " failed: " << e.what() << std::endl;
      return std::nullopt;
    }
  }

  static std::string urlEncode(const std::string& value) {
    CURL* curl = curl_easy_init();
    if (!curl) throw std::runtime_error("Failed to initialize curl for URL encoding");
    char* encoded = curl_easy_escape(curl, value.c_str(), static_cast<int>(value.length()));
    std::string result = encoded ? encoded : "";
    if (encoded) curl_free(encoded);
    curl_easy_cleanup(curl);
    return result;
  }

  std::shared_ptr<oatpp::data::mapping::ObjectMapper> m_objectMapper;
  std::unordered_map<std::string, std::optional<Quote>> m_quotes;
  std::unordered_map<std::string, std::optional<double>> m_fx;
};

#endif // QUOTE_FETCHER_H
