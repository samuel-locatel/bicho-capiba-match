#include <cstdio>
#include <fstream>
#include <string>

#include "Test.hpp"
#include "app/Catalog.hpp"
#include "http/HttpError.hpp"
#include "json/Json.hpp"

using namespace bc::app;

namespace {

std::string fixture(const std::string& name) {
  std::string dir = bctest::option("fixtures", "tests/fixtures");
  return dir + "/" + name;
}

bc::http::HttpError load_error(const std::string& path) {
  try {
    load_catalog(path);
  } catch (const bc::http::HttpError& e) {
    return e;
  }
  return bc::http::HttpError(0, "", "não lançou");
}

}  // namespace

TEST(catalog_load_5) {
  auto cat = load_catalog(fixture("catalog_5.json"));
  REQUIRE(cat != nullptr);
  CHECK_EQ(cat->pets.size(), 5u);
  CHECK_EQ(cat->ml_pets.size(), 5u);
  CHECK_EQ(cat->skipped, 0u);
  CHECK_EQ(cat->generated_at, std::string("2026-11-25T12:00:00Z"));
  CHECK_EQ(cat->especies.size(), 5u);
  CHECK(cat->especies.count("cachorro") == 1);
  REQUIRE(cat->by_id.count("p3") == 1);
  const match::Pet& p3 = cat->ml_pets[cat->by_id.at("p3")];
  CHECK(!p3.idadeAnos.has_value());
  CHECK(!p3.lat.has_value());
  const match::Pet& p1 = cat->ml_pets[cat->by_id.at("p1")];
  CHECK_EQ(p1.numVacinas, 2);
  CHECK_EQ(*p1.lat, -8.04);
  CHECK(p1.porte == match::Porte::Medio);
  const match::Pet& p4 = cat->ml_pets[cat->by_id.at("p4")];
  CHECK(p4.necessidadesEspeciais);
  CHECK_EQ(p4.especie, std::string("equino"));
  const match::Pet& p5 = cat->ml_pets[cat->by_id.at("p5")];
  CHECK_EQ(p5.raca, std::string(""));
  CHECK(cat->ml_pets[cat->by_id.at("p2")].status == match::Status::Pendente);
  CHECK_EQ(cat->pets[cat->by_id.at("p2")].json.find("raca")->as_string(), std::string("Siam\xC3\xAAs"));
  CHECK(cat->pets[cat->by_id.at("p3")].json.find("ong")->is_null());
}

TEST(catalog_with_adotado) {
  auto cat = load_catalog(fixture("catalog_with_adotado.json"));
  CHECK_EQ(cat->pets.size(), 5u);
  CHECK_EQ(cat->skipped, 1u);
  CHECK(cat->by_id.count("p6") == 0);
}

TEST(catalog_invalid_two_details_store_unchanged) {
  CatalogStore store;
  store.replace(load_catalog(fixture("catalog_5.json")));
  auto before = store.snapshot();
  bc::http::HttpError e = load_error(fixture("catalog_invalid.json"));
  CHECK_EQ(e.status, 422);
  CHECK_EQ(e.code, std::string("CATALOG_INVALID"));
  REQUIRE(e.details.is_array());
  REQUIRE(e.details.as_array().size() == 2);
  CHECK_EQ(e.details.as_array()[0].find("campo")->as_string(), std::string("pets[1].porte"));
  CHECK_EQ(e.details.as_array()[1].find("campo")->as_string(), std::string("pets[3].id"));
  CHECK(store.snapshot() == before);
  CHECK_EQ(store.snapshot()->pets.size(), 5u);
}

TEST(catalog_io_and_parse_errors) {
  bc::http::HttpError missing = load_error("/nao/existe/catalogo.json");
  CHECK_EQ(missing.status, 500);
  CHECK_EQ(missing.code, std::string("CATALOG_IO"));
  std::string tmp = bctest::option("tmp", "/tmp") + "/bc_catalog_broken.json";
  {
    std::ofstream o(tmp);
    o << "{\n  \"version\": 1,\n  \"pets\": [ tru ]\n}";
  }
  bc::http::HttpError broken = load_error(tmp);
  CHECK_EQ(broken.status, 422);
  CHECK_EQ(broken.code, std::string("CATALOG_INVALID"));
  REQUIRE(broken.extra.is_object());
  CHECK_EQ(broken.extra.find("linha")->as_number(), 3.0);
  std::remove(tmp.c_str());
}

TEST(catalog_structure_rules) {
  using bc::json::parse;
  auto fails = [](const std::string& s) {
    try {
      build_catalog(parse(s), "agora");
    } catch (const bc::http::HttpError& e) {
      return e.status == 422;
    }
    return false;
  };
  CHECK(fails("[]"));
  CHECK(fails(R"({"version":2,"pets":[]})"));
  CHECK(fails(R"({"version":1})"));
  CHECK(fails(R"({"version":1,"pets":{}})"));
  CHECK(!fails(R"({"version":1,"pets":[]})"));
  std::string base = R"({"id":"a","nome":"N","especie":"Gato","sexo":"M","porte":"Pequeno","statusAnimal":"Disponivel")";
  CHECK(!fails(R"({"version":1,"pets":[)" + base + "}]}"));
  CHECK(fails(R"({"version":1,"pets":[)" + base + R"(,"idadeAnos":41}]})"));
  CHECK(fails(R"({"version":1,"pets":[)" + base + R"(,"images":["ftp://x"]}]})"));
  CHECK(fails(R"({"version":1,"pets":[)" + base + R"(,"ong":{"latitude":91}}]})"));
  CHECK(fails(R"({"version":1,"pets":[)" + base + R"(,"castrado":"sim"}]})"));
  CHECK(fails(R"({"version":1,"pets":[)" + base + R"(,"vacinas":[1]}]})"));
  CHECK(fails(R"({"version":1,"pets":[{"id":"a","nome":"N","especie":"Gato","sexo":"M","statusAnimal":"Disponivel"}]})"));
  CHECK(!fails(R"({"version":1,"pets":[)" + base + R"(,"desconhecida":123}]})"));
  std::string many = R"({"version":1,"pets":[)";
  for (int i = 0; i < 30; ++i) many += std::string(i ? "," : "") + R"({"id":"x)" + std::to_string(i) + R"("})";
  many += "]}";
  try {
    build_catalog(parse(many), "agora");
    bctest::fail(__FILE__, __LINE__, "deveria falhar");
  } catch (const bc::http::HttpError& e) {
    CHECK_EQ(e.details.as_array().size(), 20u);
    REQUIRE(e.extra.is_object());
    CHECK(e.extra.find("truncated")->as_bool());
  }
}
