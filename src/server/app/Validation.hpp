#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "app/Errors.hpp"
#include "json/Json.hpp"
#include "ml/matcher.hpp"

namespace bc::app {

struct MatchRequest {
  match::MatchQuery query;
  std::size_t limite = 10;
  std::vector<std::string> especies_originais;
};

struct MatchValidation {
  std::optional<MatchRequest> request;
  ErrorList errors{50};
};

MatchValidation validate_match_request(const json::Value& body);

std::optional<match::Residencia> map_residencia(const std::string& s);
std::optional<match::Tempo> map_tempo(const std::string& s);

}  // namespace bc::app
