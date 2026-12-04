#include "ml/synth.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "ml/features.hpp"
#include "ml/rng.hpp"

namespace match {

namespace {

const std::vector<std::string> kEspecies = {"cachorro", "gato", "coelho", "roedor", "equino"};
const std::vector<double> kProbEspecie = {0.45, 0.35, 0.08, 0.07, 0.05};
const std::vector<double> kProbRaca = {0.5, 0.125, 0.125, 0.125, 0.125};
constexpr std::size_t kNumCores = 13;

double coordenada(Rng& rng, double centro) { return centro + (2.0 * rng.uniform01() - 1.0) * 0.3; }

std::optional<bool> triBool(Rng& rng, double pTrue, double pFalse, double pNull) {
    const std::size_t c = rng.choice({pTrue, pFalse, pNull});
    if (c == 0) return true;
    if (c == 1) return false;
    return std::nullopt;
}

std::string nomeRaca(const std::string& especie, std::size_t r) {
    return especie + "_r" + std::to_string(r);
}

std::string petId(std::size_t i) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "p%04zu", i);
    return buf;
}

Pet gerarPet(Rng& rng, std::size_t i) {
    Pet p;
    p.id = petId(i);
    const std::size_t e = rng.choice(kProbEspecie);
    p.especie = kEspecies[e];
    p.raca = nomeRaca(p.especie, rng.choice(kProbRaca));
    p.cor = "cor" + std::to_string(rng.uniformInt(kNumCores));
    if (p.especie == "cachorro") {
        p.porte = static_cast<Porte>(rng.uniformInt(3));
    } else if (p.especie == "equino") {
        p.porte = Porte::Grande;
    } else {
        p.porte = rng.choice({0.8, 0.2}) == 0 ? Porte::Pequeno : Porte::Medio;
    }
    p.sexo = rng.uniform01() < 0.5 ? Sexo::M : Sexo::F;
    if (rng.uniform01() < 0.05) {
        p.idadeAnos = std::nullopt;
    } else {
        const double u = rng.uniform01();
        p.idadeAnos = 0.1 + 14.0 * u * u;
    }
    p.castrado = triBool(rng, 0.6, 0.3, 0.1);
    p.numVacinas = static_cast<int>(rng.uniformInt(5));
    p.necessidadesEspeciais = rng.uniform01() < 0.1;
    p.sociavelPessoa = triBool(rng, 0.75, 0.15, 0.10);
    p.sociavelAnimal = triBool(rng, 0.6, 0.25, 0.15);
    p.lat = coordenada(rng, -8.05);
    p.lon = coordenada(rng, -34.9);
    p.status = Status::Disponivel;
    return p;
}

DreamProfile gerarSonho(Rng& rng) {
    DreamProfile s;
    std::optional<std::size_t> especie;
    if (rng.uniform01() >= 0.2) {
        especie = rng.choice(kProbEspecie);
        s.especies.push_back(kEspecies[*especie]);
    }
    if (rng.uniform01() >= 0.85) {
        const std::size_t e = especie.has_value() ? *especie : rng.choice(kProbEspecie);
        s.racas.push_back(nomeRaca(kEspecies[e], rng.choice(kProbRaca)));
    }
    if (rng.uniform01() >= 0.7) {
        const std::size_t n = rng.uniform01() < 0.5 ? 1 : 2;
        for (std::size_t c : rng.sampleWithoutReplacement(kNumCores, n))
            s.cores.push_back("cor" + std::to_string(c));
    }
    if (rng.uniform01() >= 0.3) {
        if (rng.uniform01() < 0.6) {
            s.portes.push_back(static_cast<Porte>(rng.uniformInt(3)));
        } else if (rng.uniform01() < 0.5) {
            s.portes = {Porte::Pequeno, Porte::Medio};
        } else {
            s.portes = {Porte::Medio, Porte::Grande};
        }
    }
    if (rng.uniform01() >= 0.6) s.sexo = rng.uniform01() < 0.5 ? Sexo::M : Sexo::F;
    if (rng.uniform01() >= 0.3) {
        const double mn = 8.0 * rng.uniform01();
        const double mx = mn + 1.0 + 5.0 * rng.uniform01();
        s.idadeMin = mn;
        s.idadeMax = mx;
    }
    s.castrado = rng.uniform01() < 0.4 ? Preferencia::Quero : Preferencia::TantoFaz;
    s.querVacinado = rng.uniform01() < 0.5;
    s.aceitaNecessidadesEspeciais = !(rng.uniform01() < 0.6);
    if (rng.uniform01() >= 0.4) {
        static const double kRaios[4] = {5.0, 10.0, 20.0, 30.0};
        s.raioKm = kRaios[rng.uniformInt(4)];
    }
    s.especieObrigatoria = false;
    return s;
}

UserContext gerarContexto(Rng& rng) {
    UserContext c;
    c.possuiCriancas = triBool(rng, 0.35, 0.55, 0.1);
    c.possuiAnimais = triBool(rng, 0.45, 0.45, 0.1);
    switch (rng.choice({0.45, 0.4, 0.1, 0.05})) {
        case 0: c.residencia = Residencia::Casa; break;
        case 1: c.residencia = Residencia::Apartamento; break;
        case 2: c.residencia = Residencia::Sitio; break;
        default: c.residencia = std::nullopt; break;
    }
    c.areaExterna = triBool(rng, 0.5, 0.4, 0.1);
    if (rng.uniform01() < 0.1) {
        c.tempo = std::nullopt;
    } else {
        c.tempo = static_cast<Tempo>(rng.uniformInt(4));
    }
    c.experienciaComAnimais = triBool(rng, 0.6, 0.3, 0.1);
    c.lat = coordenada(rng, -8.05);
    c.lon = coordenada(rng, -34.9);
    return c;
}

constexpr double kFracaoMesmaEspecie = 0.8;

std::vector<std::size_t> amostrarPorEspecie(Rng& rng, const std::vector<std::size_t>& dentro,
                                            const std::vector<std::size_t>& fora,
                                            std::size_t porUsuario) {
    const auto alvo = static_cast<std::size_t>(
        std::llround(kFracaoMesmaEspecie * static_cast<double>(porUsuario)));
    std::size_t nFora = std::min(fora.size(), porUsuario - std::min(alvo, porUsuario));
    std::size_t nDentro = std::min(dentro.size(), porUsuario - nFora);
    nFora = std::min(fora.size(), porUsuario - nDentro);
    std::vector<std::size_t> out;
    out.reserve(nDentro + nFora);
    for (std::size_t j : rng.sampleWithoutReplacement(dentro.size(), nDentro)) out.push_back(dentro[j]);
    for (std::size_t j : rng.sampleWithoutReplacement(fora.size(), nFora)) out.push_back(fora[j]);
    return out;
}

double mediana(std::vector<double> v) {
    if (v.empty()) return 0.0;
    std::sort(v.begin(), v.end());
    const std::size_t n = v.size();
    if (n % 2 == 1) return v[n / 2];
    return 0.5 * (v[n / 2 - 1] + v[n / 2]);
}

}  // namespace

Vec oracleWeights() {
    // ESP RACA COR PORTE SEXO IDADE CAST VAC NEC DIST CRI ANI ESPACO TEMPO EXP
    return Vec{4.0, 0.2, 1.0, 1.2, 0.3, 2.5, 0.5, 1.5, 1.0, 2.0, 1.0, 1.0, 1.0, 2.5, 0.5};
}

double oracleScore(const Pet& pet, const MatchQuery& q) {
    const Vec v = oracleWeights();
    const Partials p = computePartials(pet, q);
    double num = 0.0, den = 0.0;
    for (std::size_t f = 0; f < kNumFeatures; ++f) {
        if (!p.delta[f]) continue;
        num += v[f] * p.d[f];
        den += v[f];
    }
    double u = den > 0.0 ? 1.0 - num / den : 1.0;

    const UserContext& c = q.contexto;
    const DreamProfile& s = q.sonho;
    if (c.possuiCriancas == true && pet.sociavelPessoa == false) u *= 0.2;
    if (c.possuiAnimais == true && pet.sociavelAnimal == false) u *= 0.3;
    if (!s.especies.empty() &&
        std::find(s.especies.begin(), s.especies.end(), pet.especie) == s.especies.end())
        u *= 0.1;
    if (c.residencia == Residencia::Apartamento && c.areaExterna != true &&
        pet.porte == Porte::Grande && pet.especie == "cachorro")
        u *= 0.4;
    if (pet.idadeAnos.has_value() && *pet.idadeAnos < 1.0 && c.tempo.has_value() &&
        static_cast<int>(*c.tempo) <= static_cast<int>(Tempo::PoucasHoras))
        u *= 0.6;
    return u;
}

SynthData generateSynth(const SynthConfig& cfg) {
    SynthData out;
    Rng rng(cfg.seed);

    out.pets.reserve(cfg.nPets);
    for (std::size_t i = 0; i < cfg.nPets; ++i) out.pets.push_back(gerarPet(rng, i));

    std::vector<std::vector<std::size_t>> porEspecie(kEspecies.size());
    for (std::size_t i = 0; i < out.pets.size(); ++i)
        for (std::size_t e = 0; e < kEspecies.size(); ++e)
            if (out.pets[i].especie == kEspecies[e]) porEspecie[e].push_back(i);

    const std::size_t porUsuario = std::min(cfg.petsPorUsuario, cfg.nPets);
    out.consultas.reserve(cfg.nUsuarios);
    out.petsDoUsuario.reserve(cfg.nUsuarios);
    for (std::size_t u = 0; u < cfg.nUsuarios; ++u) {
        MatchQuery q;
        q.sonho = gerarSonho(rng);
        q.contexto = gerarContexto(rng);
        if (q.sonho.especies.empty()) {
            out.petsDoUsuario.push_back(rng.sampleWithoutReplacement(cfg.nPets, porUsuario));
        } else {
            std::vector<char> pedida(out.pets.size(), 0);
            for (std::size_t e = 0; e < kEspecies.size(); ++e)
                if (std::find(q.sonho.especies.begin(), q.sonho.especies.end(), kEspecies[e]) !=
                    q.sonho.especies.end())
                    for (std::size_t i : porEspecie[e]) pedida[i] = 1;
            std::vector<std::size_t> dentro, fora;
            for (std::size_t i = 0; i < out.pets.size(); ++i) (pedida[i] ? dentro : fora).push_back(i);
            out.petsDoUsuario.push_back(amostrarPorEspecie(rng, dentro, fora, porUsuario));
        }
        out.consultas.push_back(std::move(q));
    }

    out.pairs.reserve(cfg.nUsuarios * porUsuario);
    std::vector<double> us;
    us.reserve(cfg.nUsuarios * porUsuario);
    for (std::size_t u = 0; u < cfg.nUsuarios; ++u) {
        for (std::size_t idx : out.petsDoUsuario[u]) {
            const Pet& pet = out.pets[idx];
            const MatchQuery& q = out.consultas[u];
            SynthPair par{u, pet.id, toLrInput(computePartials(pet, q)), oracleScore(pet, q), 0};
            us.push_back(par.oraculo);
            out.pairs.push_back(std::move(par));
        }
    }
    out.tau = mediana(us);

    for (SynthPair& par : out.pairs) {
        const double ruido = rng.normal(0.0, cfg.ruido);
        int y = (par.oraculo + ruido > out.tau) ? 1 : 0;
        if (rng.uniform01() < cfg.taxaInversao) y = 1 - y;
        par.y = y;
    }
    return out;
}

std::vector<SynthPair> generateDataset(const SynthConfig& cfg) { return generateSynth(cfg).pairs; }

}  // namespace match
