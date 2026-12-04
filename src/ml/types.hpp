#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace match {

enum class Porte { Pequeno = 0, Medio = 1, Grande = 2 };
enum class Sexo { M, F };
enum class Status { Disponivel, Adotado, Pendente };
enum class Preferencia { TantoFaz, Quero, NaoQuero };
enum class Residencia { Apartamento, Casa, Sitio };
enum class Tempo { FinsDeSemana = 0, PoucasHoras = 1, MeioPeriodo = 2, PeriodoIntegral = 3 };

enum Feature : std::size_t {
    ESPECIE, RACA, COR, PORTE, SEXO, IDADE, CASTRADO, VACINAS,
    NECESSIDADES, DISTANCIA, CRIANCAS, OUTROS_ANIMAIS, ESPACO, TEMPO, EXPERIENCIA
};
constexpr std::size_t kNumFeatures = 15;
extern const std::array<const char*, kNumFeatures> kFeatureNames;
using Vec = std::array<double, kNumFeatures>;

struct Pet {
    std::string id, especie, raca, cor;
    Porte porte = Porte::Pequeno;
    Sexo sexo = Sexo::M;
    std::optional<double> idadeAnos;
    std::optional<bool> castrado, sociavelAnimal, sociavelPessoa;
    bool necessidadesEspeciais = false;
    int numVacinas = 0;
    Status status = Status::Disponivel;
    std::optional<double> lat, lon;
};

struct DreamProfile {
    std::vector<std::string> especies;
    bool especieObrigatoria = false;
    std::vector<std::string> racas, cores;
    std::vector<Porte> portes;
    std::optional<Sexo> sexo;
    std::optional<double> idadeMin, idadeMax;
    Preferencia castrado = Preferencia::TantoFaz;
    bool querVacinado = false;
    bool aceitaNecessidadesEspeciais = true;
    std::optional<double> raioKm;
};

struct UserContext {
    std::optional<bool> possuiCriancas, possuiAnimais, areaExterna, experienciaComAnimais;
    std::optional<Residencia> residencia;
    std::optional<Tempo> tempo;
    std::optional<double> lat, lon;
};

struct MatchQuery {
    DreamProfile sonho;
    UserContext contexto;
};

struct Partials {
    Vec d{};
    std::array<bool, kNumFeatures> delta{};
};

struct MatchResult {
    std::string petId;
    int score;
    double scoreExato, probRL, similaridade, distanciaGower, pesoComparado;
    Partials parciais;
    Vec contribuicao;
};

struct MatchConfig {
    std::size_t k = 20, limite = 10;
    double alpha = 0.7;
};

}  // namespace match
