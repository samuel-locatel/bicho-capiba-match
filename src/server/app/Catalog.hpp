#pragma once

#include <cstddef>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <shared_mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "json/Json.hpp"
#include "ml/matcher.hpp"

namespace bc::app {

struct OngInfo {
  std::optional<std::string> nome, bairro, cidade;
  std::optional<double> latitude, longitude;
};

struct PetRecord {
  std::string id, nome, especie;
  std::optional<std::string> raca, cor;
  std::string sexo, porte;
  std::optional<double> idadeAnos;
  std::optional<bool> castrado, sociavelAnimal, sociavelPessoa;
  std::optional<std::string> necessidadesEspeciais;
  std::string statusAnimal;
  std::vector<std::string> images, vacinas;
  std::optional<OngInfo> ong;
  json::Value json;
};

struct Catalog {
  std::vector<PetRecord> pets;
  std::unordered_map<std::string, std::size_t> by_id;
  std::set<std::string> especies;
  std::vector<match::Pet> ml_pets;
  std::string generated_at, loaded_at, source;
  std::size_t skipped = 0;
};

class CatalogStore {
 public:
  std::shared_ptr<const Catalog> snapshot() const {
    std::shared_lock<std::shared_mutex> lk(m_);
    return cur_;
  }
  void replace(std::shared_ptr<const Catalog> c) {
    std::unique_lock<std::shared_mutex> lk(m_);
    cur_ = std::move(c);
  }
  std::mutex& reload_mutex() { return reload_m_; }

 private:
  mutable std::shared_mutex m_;  // std::atomic<shared_ptr> só existe em C++20
  std::shared_ptr<const Catalog> cur_;
  std::mutex reload_m_;
};

constexpr std::size_t kMaxCatalogBytes = 16u * 1024u * 1024u;
constexpr std::size_t kMaxCatalogPets = 10000;
constexpr std::size_t kMaxCatalogErrors = 20;

std::shared_ptr<const Catalog> load_catalog(const std::string& path);
std::shared_ptr<const Catalog> build_catalog(const json::Value& root, const std::string& loaded_at);

}  // namespace bc::app
