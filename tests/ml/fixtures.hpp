#pragma once

#include <string>

#include "ml/types.hpp"

namespace fx {

inline match::Pet petG1(const std::string& id = "g1") {
    match::Pet p;
    p.id = id;
    p.especie = "cachorro";
    p.porte = match::Porte::Medio;
    p.idadeAnos = 4.0;
    p.castrado = true;
    return p;
}

inline match::MatchQuery queryG1() {
    match::MatchQuery q;
    q.sonho.especies = {"cachorro"};
    q.sonho.portes = {match::Porte::Pequeno};
    q.sonho.idadeMin = 1.0;
    q.sonho.idadeMax = 3.0;
    q.sonho.castrado = match::Preferencia::Quero;
    return q;
}

}  // namespace fx
