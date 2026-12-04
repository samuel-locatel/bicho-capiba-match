#pragma once

#include <array>
#include <vector>

#include "app/Catalog.hpp"
#include "json/Json.hpp"
#include "ml/matcher.hpp"

namespace bc::app {

extern const std::array<const char*, match::kNumFeatures> kFeatureJsonNames;

double round4(double v);

match::Pet to_ml_pet(const PetRecord& p);

json::Value result_to_json(const match::MatchResult& r, const Catalog& cat, const match::Model& model);
json::Value results_to_json(const std::vector<match::MatchResult>& rs, const Catalog& cat, const match::Model& model);

json::Value model_to_json(const match::Model& model);

}  // namespace bc::app
