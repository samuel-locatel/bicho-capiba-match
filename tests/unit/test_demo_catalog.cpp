#include <set>
#include <string>

#include "Test.hpp"
#include "app/Catalog.hpp"
#include "ml/matcher.hpp"

using namespace bc::app;

namespace {

std::string repo_root() { return bctest::option("fixtures", "tests/fixtures") + "/../.."; }

std::string demo_path() { return repo_root() + "/data/catalog.demo.json"; }

std::string model_path() { return bctest::option("model", repo_root() + "/models/match_model.txt"); }

}  // namespace

TEST(demo_catalog_loads_and_counts) {
  auto cat = load_catalog(demo_path());
  REQUIRE(cat != nullptr);
  CHECK_EQ(cat->source, std::string("demo"));
  CHECK_EQ(cat->pets.size(), 31u);
  CHECK_EQ(cat->ml_pets.size(), 31u);
  CHECK_EQ(cat->skipped, 1u);
  CHECK(cat->by_id.count("demo-01") == 1);
  CHECK(cat->by_id.count("demo-13") == 0);

  const std::set<std::string> expected{"cachorro", "gato", "coelho", "roedor", "equino"};
  CHECK(cat->especies == expected);

  std::size_t pendentes = 0;
  std::set<std::string> nomes;
  for (const PetRecord& p : cat->pets) {
    if (p.statusAnimal == "Pendente") ++pendentes;
    nomes.insert(p.nome);
  }
  CHECK_EQ(pendentes, 2u);
  CHECK_EQ(nomes.size(), cat->pets.size());
}

TEST(demo_catalog_ranks_dream_profile) {
  auto cat = load_catalog(demo_path());
  REQUIRE(cat != nullptr);

  match::Matcher matcher;
  std::string erro;
  REQUIRE(matcher.load(model_path(), &erro));

  match::MatchQuery q;
  q.sonho.especies = {"cachorro"};
  q.sonho.portes = {match::Porte::Pequeno};
  q.sonho.idadeMin = 1.0;
  q.sonho.idadeMax = 4.0;
  q.sonho.castrado = match::Preferencia::Quero;

  auto res = matcher.rank(cat->ml_pets, q);
  REQUIRE(!res.empty());
  CHECK(res.size() <= 10u);

  REQUIRE(cat->by_id.count(res.front().petId) == 1);
  const PetRecord& top = cat->pets[cat->by_id.at(res.front().petId)];
  CHECK_EQ(top.especie, std::string("Cachorro"));
  CHECK_EQ(top.porte, std::string("Pequeno"));

  for (std::size_t i = 1; i < res.size(); ++i) {
    CHECK(res[i - 1].scoreExato >= res[i].scoreExato);
    CHECK(res[i - 1].score >= res[i].score);
  }
}
