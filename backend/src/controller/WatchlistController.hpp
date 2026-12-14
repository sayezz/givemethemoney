#ifndef WATCHLIST_CONTROLLER_H
#define WATCHLIST_CONTROLLER_H

#include "oatpp/web/server/api/ApiController.hpp"
#include "oatpp/core/macro/codegen.hpp"
#include "../dto/DTOs.hpp"
#include "../database/Database.hpp"
#include "../repository/WatchlistRepository.hpp"
#include "../utils/CorsUtils.hpp"
#include "../utils/JwtUtils.hpp"
#include <memory>
#include <cstdlib>
#include <string>

#include OATPP_CODEGEN_BEGIN(ApiController)

class WatchlistController : public oatpp::web::server::api::ApiController {
public:
  WatchlistController(const std::shared_ptr<ObjectMapper>& objectMapper,
                      std::shared_ptr<Database> database)
    : oatpp::web::server::api::ApiController(objectMapper),
      m_repo(std::make_shared<WatchlistRepository>(database->getExecutor())) {
    const char* secret = std::getenv("JWT_SECRET");
    if (!secret || std::string(secret).empty()) {
      throw std::runtime_error("JWT_SECRET environment variable must be set");
    }
    m_jwtSecret = secret;
  }

  ENDPOINT("GET", "/api/watchlist", getWatchlist,
           REQUEST(std::shared_ptr<IncomingRequest>, request)) {
    int userId = 0;
    auto authError = authenticate(request, userId);
    if (authError) return authError;
    auto result = m_repo->findByUserId(oatpp::Int32(userId));
    if (!result->isSuccess()) return errorResponse(Status::CODE_400, "Failed to load watchlist");
    auto response = WatchlistListResponseDto::createShared();
    response->success = true;
    response->items = result->fetch<oatpp::Vector<oatpp::Object<WatchlistItemDto>>>();
    return createCorsDtoResponse(Status::CODE_200, response);
  }

  ENDPOINT("POST", "/api/watchlist", createItem,
           REQUEST(std::shared_ptr<IncomingRequest>, request),
           BODY_DTO(Object<WatchlistRequestDto>, body)) {
    int userId = 0;
    auto authError = authenticate(request, userId);
    if (authError) return authError;
    if (!body->ticker || body->ticker->empty()) return errorResponse(Status::CODE_400, "ticker is required");
    if (body->ticker->size() > 20) return errorResponse(Status::CODE_400, "ticker is too long");

    std::string validationError;
    if (!validateAlert(body, validationError)) return errorResponse(Status::CODE_400, validationError);

    oatpp::String name = body->name && !body->name->empty() ? body->name : body->ticker;
    auto result = m_repo->create(
      oatpp::Int32(userId), body->ticker, name, body->currency,
      body->alert_price, direction(body), oatpp::Boolean(alertActive(body)));
    if (!result->isSuccess()) return errorResponse(Status::CODE_400, "Failed to add to watchlist");
    auto rows = result->fetch<oatpp::Vector<oatpp::Object<WatchlistItemDto>>>();
    if (rows->empty()) return errorResponse(Status::CODE_400, "Failed to add to watchlist");
    auto response = WatchlistResponseDto::createShared();
    response->success = true; response->message = "Added to watchlist"; response->item = rows[0];
    return createCorsDtoResponse(Status::CODE_201, response);
  }

  // Updates the price alert. Any update re-arms a previously triggered alert.
  ENDPOINT("PUT", "/api/watchlist/{id}", updateItem,
           REQUEST(std::shared_ptr<IncomingRequest>, request),
           PATH(Int32, id),
           BODY_DTO(Object<WatchlistRequestDto>, body)) {
    int userId = 0;
    auto authError = authenticate(request, userId);
    if (authError) return authError;

    std::string validationError;
    if (!validateAlert(body, validationError)) return errorResponse(Status::CODE_400, validationError);

    auto result = m_repo->updateAlert(
      id, oatpp::Int32(userId), body->alert_price, direction(body), oatpp::Boolean(alertActive(body)));
    if (!result->isSuccess()) return errorResponse(Status::CODE_400, "Failed to update alert");
    auto rows = result->fetch<oatpp::Vector<oatpp::Object<WatchlistItemDto>>>();
    if (rows->empty()) return errorResponse(Status::CODE_404, "Watchlist entry not found");
    auto response = WatchlistResponseDto::createShared();
    response->success = true; response->message = "Alert updated"; response->item = rows[0];
    return createCorsDtoResponse(Status::CODE_200, response);
  }

  ENDPOINT("DELETE", "/api/watchlist/{id}", deleteItem,
           REQUEST(std::shared_ptr<IncomingRequest>, request),
           PATH(Int32, id)) {
    int userId = 0;
    auto authError = authenticate(request, userId);
    if (authError) return authError;
    auto result = m_repo->deleteById(id, oatpp::Int32(userId));
    if (!result->isSuccess()) return errorResponse(Status::CODE_400, "Failed to delete watchlist entry");
    auto response = ErrorResponseDto::createShared();
    response->success = true; response->message = "Watchlist entry deleted";
    return createCorsDtoResponse(Status::CODE_200, response);
  }

  ENDPOINT("OPTIONS", "/api/watchlist", optionsWatchlist) { return createCorsPreflightResponse(); }
  ENDPOINT("OPTIONS", "/api/watchlist/{id}", optionsWatchlistById) { return createCorsPreflightResponse(); }

private:
  static bool alertActive(const oatpp::Object<WatchlistRequestDto>& body) {
    return body->alert_active ? *body->alert_active : false;
  }

  static oatpp::String direction(const oatpp::Object<WatchlistRequestDto>& body) {
    return body->alert_direction && *body->alert_direction == "below"
      ? oatpp::String("below") : oatpp::String("above");
  }

  static bool validateAlert(const oatpp::Object<WatchlistRequestDto>& body, std::string& error) {
    if (body->alert_direction && *body->alert_direction != "above" && *body->alert_direction != "below") {
      error = "alert_direction must be 'above' or 'below'";
      return false;
    }
    if (body->alert_price && *body->alert_price <= 0.0) {
      error = "alert_price must be greater than 0";
      return false;
    }
    if (alertActive(body) && !body->alert_price) {
      error = "alert_price is required to activate the alert";
      return false;
    }
    return true;
  }

  template <class T>
  std::shared_ptr<OutgoingResponse> createCorsDtoResponse(const Status& status, const T& dto) {
    auto response = createDtoResponse(status, dto);
    CorsUtils::apply(response);
    return response;
  }
  std::shared_ptr<OutgoingResponse> createCorsPreflightResponse() {
    auto response = createResponse(Status::CODE_204, "");
    CorsUtils::apply(response);
    return response;
  }
  std::shared_ptr<OutgoingResponse> errorResponse(const Status& status, const std::string& message) {
    auto error = ErrorResponseDto::createShared();
    error->success = false; error->message = message;
    return createCorsDtoResponse(status, error);
  }
  std::shared_ptr<OutgoingResponse> authenticate(const std::shared_ptr<IncomingRequest>& request, int& userId) {
    auto authHeader = request->getHeader("Authorization");
    if (!authHeader) return errorResponse(Status::CODE_401, "Missing Authorization header");
    std::string headerValue = *authHeader;
    const std::string prefix = "Bearer ";
    if (headerValue.rfind(prefix, 0) != 0) return errorResponse(Status::CODE_401, "Invalid Authorization header");
    std::string token = headerValue.substr(prefix.length());
    std::string email;
    if (!JwtUtils::verify(token, m_jwtSecret, userId, email)) return errorResponse(Status::CODE_401, "Invalid or expired token");
    return nullptr;
  }

  std::shared_ptr<WatchlistRepository> m_repo;
  std::string m_jwtSecret;
};

#include OATPP_CODEGEN_END(ApiController)

#endif // WATCHLIST_CONTROLLER_H
