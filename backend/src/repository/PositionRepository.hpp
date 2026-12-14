#ifndef POSITION_REPOSITORY_H
#define POSITION_REPOSITORY_H

#include "oatpp-postgresql/orm.hpp"
#include "../dto/DTOs.hpp"

#include OATPP_CODEGEN_BEGIN(DbClient)

class PositionRepository : public oatpp::orm::DbClient {
public:

  PositionRepository(const std::shared_ptr<oatpp::orm::Executor>& executor)
    : oatpp::orm::DbClient(executor)
  {}

  QUERY(findByUserId,
        "SELECT id, name, ticker, "
        "CAST(quantity AS float8) AS quantity, "
        "CAST(purchase_cost AS float8) AS purchase_cost, "
        "CAST(purchase_fee AS float8) AS purchase_fee, "
        "CAST(purchase_fee_fixed AS float8) AS purchase_fee_fixed, "
        "CAST(purchase_fee_percent AS float8) AS purchase_fee_percent, "
        "CAST(sell_fee AS float8) AS sell_fee, "
        "CAST(sell_fee_fixed AS float8) AS sell_fee_fixed, "
        "CAST(sell_fee_percent AS float8) AS sell_fee_percent, "
        "CAST(tax_rate AS float8) AS tax_rate, "
        "CAST(highest_price AS float8) AS highest_price, "
        "CAST(trailing_stop_percent AS float8) AS trailing_stop_percent, "
        "trailing_stop_active, "
        "ts_notification_sent, "
        "ts_stop_hit_sent, "
        "quote_provider, "
        "CAST(purchase_date AS text) AS purchase_date, "
        "CAST(created_at AS text) AS created_at "
        "FROM positions WHERE user_id = :userId ORDER BY purchase_date DESC, created_at DESC",
        PARAM(oatpp::Int32, userId))

  QUERY(create,
        "INSERT INTO positions "
        "(user_id, name, ticker, quantity, purchase_cost, purchase_fee, purchase_fee_fixed, purchase_fee_percent, sell_fee, sell_fee_fixed, sell_fee_percent, tax_rate, quote_provider, purchase_date) "
        "VALUES "
        "(:userId, :name, :ticker, CAST(:quantity AS numeric), CAST(:purchaseCost AS numeric), "
        "CAST(:purchaseFee AS numeric), CAST(:purchaseFeeFixed AS numeric), CAST(:purchaseFeePercent AS numeric), "
        "CAST(:sellFee AS numeric), CAST(:sellFeeFixed AS numeric), CAST(:sellFeePercent AS numeric), CAST(:taxRate AS numeric), :quoteProvider, "
        "COALESCE(CAST(:purchaseDate AS date), CURRENT_DATE)) "
        "RETURNING id, name, ticker, "
        "CAST(quantity AS float8) AS quantity, "
        "CAST(purchase_cost AS float8) AS purchase_cost, "
        "CAST(purchase_fee AS float8) AS purchase_fee, "
        "CAST(purchase_fee_fixed AS float8) AS purchase_fee_fixed, "
        "CAST(purchase_fee_percent AS float8) AS purchase_fee_percent, "
        "CAST(sell_fee AS float8) AS sell_fee, "
        "CAST(sell_fee_fixed AS float8) AS sell_fee_fixed, "
        "CAST(sell_fee_percent AS float8) AS sell_fee_percent, "
        "CAST(tax_rate AS float8) AS tax_rate, "
        "CAST(highest_price AS float8) AS highest_price, "
        "CAST(trailing_stop_percent AS float8) AS trailing_stop_percent, "
        "trailing_stop_active, "
        "ts_notification_sent, "
        "ts_stop_hit_sent, "
        "quote_provider, "
        "CAST(purchase_date AS text) AS purchase_date, "
        "CAST(created_at AS text) AS created_at",
        PARAM(oatpp::Int32, userId),
        PARAM(oatpp::String, name),
        PARAM(oatpp::String, ticker),
        PARAM(oatpp::Float64, quantity),
        PARAM(oatpp::Float64, purchaseCost),
        PARAM(oatpp::Float64, purchaseFee),
        PARAM(oatpp::Float64, purchaseFeeFixed),
        PARAM(oatpp::Float64, purchaseFeePercent),
        PARAM(oatpp::Float64, sellFee),
        PARAM(oatpp::Float64, sellFeeFixed),
        PARAM(oatpp::Float64, sellFeePercent),
        PARAM(oatpp::Float64, taxRate),
        PARAM(oatpp::String, quoteProvider),
        PARAM(oatpp::String, purchaseDate))

  QUERY(findById,
        "SELECT id, name, ticker, "
        "CAST(quantity AS float8) AS quantity, "
        "CAST(purchase_cost AS float8) AS purchase_cost, "
        "CAST(purchase_fee AS float8) AS purchase_fee, "
        "CAST(purchase_fee_fixed AS float8) AS purchase_fee_fixed, "
        "CAST(purchase_fee_percent AS float8) AS purchase_fee_percent, "
        "CAST(sell_fee AS float8) AS sell_fee, "
        "CAST(sell_fee_fixed AS float8) AS sell_fee_fixed, "
        "CAST(sell_fee_percent AS float8) AS sell_fee_percent, "
        "CAST(tax_rate AS float8) AS tax_rate, "
        "CAST(highest_price AS float8) AS highest_price, "
        "CAST(trailing_stop_percent AS float8) AS trailing_stop_percent, "
        "trailing_stop_active, ts_notification_sent, ts_stop_hit_sent, quote_provider, "
        "CAST(purchase_date AS text) AS purchase_date, "
        "CAST(created_at AS text) AS created_at "
        "FROM positions WHERE id = :id AND user_id = :userId",
        PARAM(oatpp::Int32, id),
        PARAM(oatpp::Int32, userId))

  QUERY(deleteById,
        "DELETE FROM positions WHERE id = :id AND user_id = :userId",
        PARAM(oatpp::Int32, id),
        PARAM(oatpp::Int32, userId))

  QUERY(setTrailingStop,
        "UPDATE positions SET trailing_stop_active = :active, "
        "trailing_stop_percent = CAST(:trailingStopPercent AS numeric), "
        "highest_price = CAST(:highestPrice AS numeric), "
        "ts_notification_sent = :notificationSent, "
        // Any user change to the stop re-arms the "stop hit" email.
        "ts_stop_hit_sent = FALSE "
        "WHERE id = :id AND user_id = :userId",
        PARAM(oatpp::Int32, id),
        PARAM(oatpp::Int32, userId),
        PARAM(oatpp::Boolean, active),
        PARAM(oatpp::Float64, trailingStopPercent),
        PARAM(oatpp::Float64, highestPrice),
        PARAM(oatpp::Boolean, notificationSent))

  // --- background trailing-stop checker --------------------------------------
  // Positions that still need an activation email or have a running stop.
  QUERY(findMonitored,
        "SELECT p.id, p.ticker, p.name, "
        "CAST(p.quantity AS float8) AS quantity, "
        "CAST(p.purchase_cost AS float8) AS purchase_cost, "
        "CAST(p.purchase_fee AS float8) AS purchase_fee, "
        "CAST(p.sell_fee_fixed AS float8) AS sell_fee_fixed, "
        "CAST(p.sell_fee_percent AS float8) AS sell_fee_percent, "
        "CAST(p.tax_rate AS float8) AS tax_rate, "
        "CAST(p.highest_price AS float8) AS highest_price, "
        "CAST(p.trailing_stop_percent AS float8) AS trailing_stop_percent, "
        "p.trailing_stop_active, p.ts_notification_sent, p.ts_stop_hit_sent, u.email "
        "FROM positions p JOIN users u ON u.id = p.user_id "
        "WHERE p.quantity > 0 AND (p.ts_notification_sent = FALSE "
        "OR (p.trailing_stop_active = TRUE AND p.ts_stop_hit_sent = FALSE))")

  // Ratchet the high-water mark up (never down), only while the stop runs.
  QUERY(raiseHighestPrice,
        "UPDATE positions SET highest_price = CAST(:price AS numeric) "
        "WHERE id = :id AND trailing_stop_active = TRUE "
        "AND (highest_price IS NULL OR highest_price < CAST(:price AS numeric))",
        PARAM(oatpp::Int32, id),
        PARAM(oatpp::Float64, price))

  // Atomic claims so each email is sent at most once.
  QUERY(claimActivationNotification,
        "UPDATE positions SET ts_notification_sent = TRUE "
        "WHERE id = :id AND ts_notification_sent = FALSE RETURNING id",
        PARAM(oatpp::Int32, id))

  QUERY(releaseActivationNotification,
        "UPDATE positions SET ts_notification_sent = FALSE WHERE id = :id",
        PARAM(oatpp::Int32, id))

  QUERY(claimStopHitNotification,
        "UPDATE positions SET ts_stop_hit_sent = TRUE "
        "WHERE id = :id AND trailing_stop_active = TRUE AND ts_stop_hit_sent = FALSE RETURNING id",
        PARAM(oatpp::Int32, id))

  QUERY(releaseStopHitNotification,
        "UPDATE positions SET ts_stop_hit_sent = FALSE WHERE id = :id",
        PARAM(oatpp::Int32, id))

  QUERY(setQuoteProvider,
        "UPDATE positions SET quote_provider = :provider WHERE id = :id AND user_id = :userId",
        PARAM(oatpp::Int32, id),
        PARAM(oatpp::Int32, userId),
        PARAM(oatpp::String, provider))

};

#include OATPP_CODEGEN_END(DbClient)

#endif // POSITION_REPOSITORY_H
