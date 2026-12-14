#ifndef WATCHLIST_REPOSITORY_H
#define WATCHLIST_REPOSITORY_H

#include "oatpp-postgresql/orm.hpp"
#include "../dto/DTOs.hpp"

#include OATPP_CODEGEN_BEGIN(DbClient)

#define WATCHLIST_COLUMNS \
  "id, ticker, name, currency, " \
  "CAST(alert_price AS float8) AS alert_price, " \
  "alert_direction, alert_active, " \
  "CAST(alert_triggered_at AS text) AS alert_triggered_at, " \
  "CAST(triggered_price AS float8) AS triggered_price, " \
  "CAST(last_price AS float8) AS last_price, " \
  "CAST(last_checked_at AS text) AS last_checked_at, " \
  "CAST(created_at AS text) AS created_at "

class WatchlistRepository : public oatpp::orm::DbClient {
public:
  explicit WatchlistRepository(const std::shared_ptr<oatpp::orm::Executor>& executor)
    : oatpp::orm::DbClient(executor)
  {}

  QUERY(findByUserId,
        "SELECT " WATCHLIST_COLUMNS
        "FROM watchlist WHERE user_id = :userId ORDER BY created_at ASC, id ASC",
        PARAM(oatpp::Int32, userId))

  QUERY(create,
        "INSERT INTO watchlist (user_id, ticker, name, currency, alert_price, alert_direction, alert_active) "
        "VALUES (:userId, :ticker, :name, :currency, CAST(:alertPrice AS numeric), :alertDirection, :alertActive) "
        "RETURNING " WATCHLIST_COLUMNS,
        PARAM(oatpp::Int32, userId),
        PARAM(oatpp::String, ticker),
        PARAM(oatpp::String, name),
        PARAM(oatpp::String, currency),
        PARAM(oatpp::Float64, alertPrice),
        PARAM(oatpp::String, alertDirection),
        PARAM(oatpp::Boolean, alertActive))

  // Any change to the alert re-arms it (clears the triggered state).
  QUERY(updateAlert,
        "UPDATE watchlist SET alert_price = CAST(:alertPrice AS numeric), "
        "alert_direction = :alertDirection, alert_active = :alertActive, "
        "alert_triggered_at = NULL, triggered_price = NULL "
        "WHERE id = :id AND user_id = :userId "
        "RETURNING " WATCHLIST_COLUMNS,
        PARAM(oatpp::Int32, id),
        PARAM(oatpp::Int32, userId),
        PARAM(oatpp::Float64, alertPrice),
        PARAM(oatpp::String, alertDirection),
        PARAM(oatpp::Boolean, alertActive))

  QUERY(deleteById,
        "DELETE FROM watchlist WHERE id = :id AND user_id = :userId",
        PARAM(oatpp::Int32, id),
        PARAM(oatpp::Int32, userId))

  // --- background checker ----------------------------------------------------
  QUERY(findArmedAlerts,
        "SELECT w.id, w.ticker, w.name, w.currency, "
        "CAST(w.alert_price AS float8) AS alert_price, w.alert_direction, u.email "
        "FROM watchlist w JOIN users u ON u.id = w.user_id "
        "WHERE w.alert_active = TRUE AND w.alert_triggered_at IS NULL AND w.alert_price IS NOT NULL")

  QUERY(updateLastPrice,
        "UPDATE watchlist SET last_price = CAST(:price AS numeric), last_checked_at = CURRENT_TIMESTAMP, "
        "currency = COALESCE(currency, :currency) WHERE id = :id",
        PARAM(oatpp::Int32, id),
        PARAM(oatpp::Float64, price),
        PARAM(oatpp::String, currency))

  // Atomically claim the trigger so an alert can only fire once.
  QUERY(markTriggered,
        "UPDATE watchlist SET alert_triggered_at = CURRENT_TIMESTAMP, "
        "triggered_price = CAST(:price AS numeric) "
        "WHERE id = :id AND alert_triggered_at IS NULL RETURNING id",
        PARAM(oatpp::Int32, id),
        PARAM(oatpp::Float64, price))

  // Release a claimed trigger again (e.g. the email could not be sent) so the
  // next check retries it.
  QUERY(unmarkTriggered,
        "UPDATE watchlist SET alert_triggered_at = NULL, triggered_price = NULL WHERE id = :id",
        PARAM(oatpp::Int32, id))
};

#undef WATCHLIST_COLUMNS

#include OATPP_CODEGEN_END(DbClient)

#endif // WATCHLIST_REPOSITORY_H
