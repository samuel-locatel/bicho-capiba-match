#pragma once

#include "ml/types.hpp"

namespace match {

double haversineKm(double lat1, double lon1, double lat2, double lon2);
Partials computePartials(const Pet&, const MatchQuery&);
Vec toLrInput(const Partials&);

int userSpace(Residencia r, const std::optional<bool>& areaExterna);
int petSpaceNeed(const Pet&);
int petTimeNeed(const Pet&);

}  // namespace match
