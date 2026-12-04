# Plano de ML: "Meu Pet dos Sonhos"

Algoritmos já decididos (ver `DECISAO-ALGORITMOS.md`): **Gower + KNN + Regressão Logística (RL)**.
Tudo em **C++17, só biblioteca padrão**, como biblioteca estática `libmatch_ml`, sem nenhuma dependência de HTTP ou JSON.
O servidor HTTP (feito por outro agente) converte JSON e banco de dados para as structs da seção 6 e chama `Matcher::rank`.

Fluxo de uma busca:

```
pets (structs) + consulta (sonho + contexto do usuário)
  → filtros rígidos (status, espécie obrigatória, necessidades especiais recusadas)
  → parciais d_f por campo (features.cpp)
  → Gower ponderado → KNN: os k mais próximos
  → RL: p = σ(b + Σ θ_f·x_f)
  → score = round(100·(α·min(1, p/pMax) + (1−α)·S)) → ordena por score → top `limite`
```

---

## 1. Conjunto de features

Os nomes e a ordem do enum `Feature` são fixos. Essa ordem é usada no arquivo do modelo e nos vetores da RL.
`d_f ∈ [0,1]` é a distância parcial do campo f. `δ_f ∈ {0,1}` indica se o campo foi comparado.
Pela regra geral, `δ_f = 0` quando o usuário marcou "tanto faz" (curinga) **ou** quando falta o dado de um dos lados.

### 1a. Campos do pet comparados com o "sonho" (o que o usuário pediu)

| # | Feature | Tipo | Lado do pet | Lado do sonho (curinga = `δ=0`) | `d_f` |
|---|---|---|---|---|---|
| 0 | `ESPECIE` | categórica (conjunto) | `especie` (chave normalizada) | `especies` (vetor; vazio = curinga) | 0 se pertence ao conjunto, senão 1 |
| 1 | `RACA` | categórica (conjunto) | `raca` (id em string) | `racas` (vazio = curinga) | 0 se pertence, senão 1 |
| 2 | `COR` | categórica (conjunto) | `cor` (id em string) | `cores` (vazio = curinga) | 0 se pertence, senão 1 |
| 3 | `PORTE` | ordinal: P=0, M=1, G=2 | `porte` | `portes` (vazio = curinga) | `min_{v∈portes} \|pet−v\| / 2` |
| 4 | `SEXO` | categórica | `sexo` | `optional<Sexo>` (vazio = curinga) | 0 se igual, senão 1 |
| 5 | `IDADE` | numérica (anos) | `idadeAnos` (opcional) | `idadeMin` e/ou `idadeMax` (um dos lados pode ficar aberto; os dois vazios = curinga) | `clamp(distância até o intervalo / 15, 0, 1)`; 0 se a idade está dentro do intervalo |
| 6 | `CASTRADO` | booleana | `castrado` (opcional) | `Preferencia`: TantoFaz (curinga) / Quero / NaoQuero | Quero: 0 se castrado, senão 1. NaoQuero: o inverso |
| 7 | `VACINAS` | numérica (contagem) | `numVacinas` | `querVacinado` (false = curinga) | `1 − min(n,3)/3` |
| 8 | `NECESSIDADES` | booleana | `necessidadesEspeciais` (true se o texto não é nulo nem vazio depois do trim) | `aceitaNecessidadesEspeciais` (true = curinga) | 1 se o pet tem necessidades especiais, senão 0 |
| 9 | `DISTANCIA` | numérica (km) | `lat`/`lon` da ONG | `raioKm` (vazio = curinga); precisa de `lat`/`lon` do usuário | `clamp((haversine − raioKm) / 50, 0, 1)` |

### 1b. Compatibilidade com o contexto do usuário (questionário, não o sonho)

Cada linha só entra na conta (`δ=1`) quando a condição de "ativo" é verdadeira e o dado do pet existe.

| # | Feature | Ativo quando | `d_f` |
|---|---|---|---|
| 10 | `CRIANCAS` | `possuiCriancas == true` e `sociavelPessoa` conhecido | 1 se `sociavelPessoa == false`, senão 0 |
| 11 | `OUTROS_ANIMAIS` | `possuiAnimais == true` e `sociavelAnimal` conhecido | 1 se `sociavelAnimal == false`, senão 0 |
| 12 | `ESPACO` | `residencia` conhecida | `max(0, necessidade − espaço) / 3` (escalas abaixo) |
| 13 | `TEMPO` | `tempo` conhecido | `max(0, necTempo − tempo) / 3` |
| 14 | `EXPERIENCIA` | `experienciaComAnimais` conhecido | se `false`: 1 se o pet tem necessidades especiais ou é `equino`, senão 0. Se `true`: 0 |

Escalas usadas nas linhas 12 e 13:

| Escala | Valores |
|---|---|
| espaço do usuário | Apartamento: 0 sem área externa, 1 com área. Casa: 1 sem área, 2 com área. Sítio: 3. `areaExterna` nulo conta como `false` |
| necessidade de espaço do pet | `equino` = 3; nos demais, o índice do porte (0, 1, 2) |
| tempo do usuário (ordinal) | `fins-de-semana` = 0, `poucas-horas` = 1, `meio-periodo` = 2, `periodo-integral` = 3 |
| necessidade de tempo do pet | `clamp(1 + [idade < 1] + [necessidadesEspeciais], 0, 3)`; idade ausente conta como 0 no termo do filhote |

### 1c. Conversão de strings (feita pelo servidor antes de chamar o ML)

| Campo de origem | Mapeamento |
|---|---|
| `Especie.nome` | minúsculas e sem acento: `cachorro`, `gato`, `coelho`, `equino`, `roedor` |
| `tipoResidencia` | `casa` → Casa; `apartamento` → Apartamento; `sitio` e `chacara` → Sitio; `outros`, `""` e null → `nullopt` |
| `tempoDisponivel` | as 4 strings da tabela acima; qualquer outra → `nullopt` |
| idade | `dataNascimento` → `(hoje − data) / 365.25`. Se não houver, extrai o primeiro número do texto `idade` (se o texto contém "mes", divide por 12). Se falhar → `nullopt` |
| distância | **o ML calcula** por haversine (R = 6371 km), a partir dos `double` lat/lon que o servidor passa |
| `statusAnimal` | `Disponivel`, `Adotado`, `Pendente` → enum |

**Decisão (ausente = curinga = match perfeito):** nos três casos `x_f = δ_f·d_f = 0`, então nenhum deles gera penalidade.
Isso é aceito e documentado: um dado desconhecido não pune o pet.
Não existe uma feature extra de "cobertura". O Gower faz o mesmo, porque o denominador `Σwδ` só soma os campos comparados.

---

## 2. Gower

`D = Σ_f w_f·δ_f·d_f / Σ_f w_f·δ_f`. A similaridade é `S = 1 − D`.
Quando `Σ w_f·δ_f = 0` (tudo curinga), `D = 0` e `pesoComparado = 0`.

| Item | Regra |
|---|---|
| Parcial categórica | 0 ou 1 (pertence ao conjunto aceito) |
| Parcial ordinal | `\|a−b\| / (níveis − 1)` |
| Parcial numérica | `\|x − alvo\| / R` com **R fixo** (idade R = 15 anos, distância R = 50 km), com clamp em [0,1]. *Desvio do Gower clássico, que usa a amplitude da amostra.* Com 5 pets a amplitude amostral seria instável, e o R fixo torna os testes determinísticos |
| Parcial booleana | assimétrica, conforme a preferência (seção 1) |
| Ausente ou curinga | `δ = 0`: o campo sai do numerador e do denominador |
| Pesos | os padrões abaixo, também depois do treino (Desvios §22: os pesos aprendidos `max(0.05, −θ_f)` deixavam campos importantes quase sem peso na régua) |

Pesos padrão (usados no modo sem modelo, no modelo treinado e como baseline "Gower ponderado" B1):

| ESPECIE | RACA | COR | PORTE | SEXO | IDADE | CASTRADO | VACINAS | NECESSIDADES | DISTANCIA | CRIANCAS | OUTROS_ANIMAIS | ESPACO | TEMPO | EXPERIENCIA |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 3.0 | 0.5 | 0.5 | 2.0 | 0.5 | 1.5 | 1.0 | 1.0 | 2.0 | 1.0 | 3.0 | 2.5 | 2.0 | 1.5 | 1.5 |

---

## 3. KNN

| Item | Decisão |
|---|---|
| Papel | busca de candidatos: os k pets mais próximos (menor `D`) do perfil desejado |
| Filtros rígidos (antes do Gower) | `status == Disponivel`; se `especieObrigatoria == true`, `especie ∈ especies`; se `aceitaNecessidadesEspeciais == false`, o pet não pode ter `necessidadesEspeciais` (regra de produto, Desvios §19; a feature NECESSIDADES continua no score) |
| k | `MatchConfig.k = 20` (se houver menos candidatos, usa todos) |
| Desempate no KNN | menor `D`, depois maior `pesoComparado` (Σwδ), depois `petId` em ordem lexicográfica crescente |
| Reordenação | os k vizinhos recebem score (seção 4) e são ordenados por **`scoreExato` decrescente** (o mesmo número que vai para a tela). Desempate: maior `pesoComparado` (mais campos comparados), depois `petId` crescente (Desvios §20) |
| Saída | os primeiros `MatchConfig.limite = 10` como `vector<MatchResult>` (seção 6) |
| Lista vazia | sem candidatos depois do filtro → vetor vazio (não é erro) |

---

## 4. Regressão Logística

| Item | Decisão |
|---|---|
| Entrada `x` | 15 valores `x_f = δ_f·d_f ∈ [0,1]`, na ordem do enum. Já estão em [0,1], então não há padronização |
| Modelo | `p = σ(b + Σ θ_f·x_f)`. Esperado: `θ_f < 0` (mais distância, menos compatível) |
| σ estável | se z ≥ 0: `1/(1+e^{−z})`; senão: `e^{z}/(1+e^{z})` |
| Perda | `J = (1/Σs_i)·Σ s_i·BCE(p_i, y_i) + (λ/2)·Σθ_f²`. O bias **não** é regularizado. `s_i` é o peso da amostra (padrão 1). No log, p fica limitado a [1e-12, 1−1e-12] |
| L2 | λ = 1e-3 |
| Otimizador | gradiente descendente em lote completo: `θ ← θ − lr·∇θ J`, `b ← b − lr·∂J/∂b`, com `∇θ = (1/Σs)·Σ s_i(p_i−y_i)x_i + λθ` |
| Inicialização e lr | θ = 0, b = 0; lr = 0.5 |
| Épocas e parada | no máximo 5000. Calcula a perda de validação (sem o termo L2) a cada época e guarda o melhor (θ, b). Para se a melhora for < 1e-6 durante 200 épocas seguidas |
| Balanceamento | o rótulo usa a mediana como limiar. Com a amostragem do Desvios §18, a taxa medida é ≈0,464 no conjunto e 0,469 no treino, e o balanceamento fica desligado (antes era ≈0,665, Desvios 16-17). Se a taxa de positivos no treino ficar fora de [0.4, 0.6], usa `s_i = N/(2·N_classe)` |
| Volta para o Gower | **não volta mais** (Desvios §22). O Gower e o KNN usam `defaultWeights()` (§2), e `model.pesos` grava esses pesos. `weightsFromTheta` (`max(0.05, −θ_f)`) continua na biblioteca, mas o `match_train` não usa |
| Score final | `S` = similaridade de Gower com `model.pesos` (os padrões). `p̃ = min(1, p/pMax)`, com `pMax` = maior p no treino (chave `p_max` do modelo; ausente = 1; Desvios §21). `scoreExato = α·p̃ + (1−α)·S`, com α = 0.7. `score = lround(100·scoreExato)` (inteiro de 0 a 100). `probRL` é o p cru |
| Origem de k e α | `Model` (arquivo) define os valores padrão; um `MatchConfig` passado explicitamente para `rank` substitui esses valores. O `MatchConfig` padrão é `{k: model.k, limite: 10, alpha: model.alpha}`, e a validação vale para o valor efetivo |
| Sem modelo carregado | pesos padrão, `score = lround(100·S)`, `p` não é calculado (`probRL = -1`) |
| Explicação | `contribuicao_f = θ_f·x_f`. O servidor pode mostrar os 3 campos mais negativos como "pontos de atenção" (a forma de exibir é decisão de UI, fora deste plano) |

### 4a. Gerador sintético (`synth`)

O RNG é `std::mt19937_64` com seed 42. **Proibido** usar `std::uniform_*_distribution`, `std::normal_distribution` e `std::shuffle`, porque o stream de saída muda entre libc++ (Mac) e libstdc++ (Linux). Implementar à mão:

| Função | Implementação |
|---|---|
| `uniform01` | `(rng() >> 11) * 0x1.0p-53` |
| `uniformInt(n)` | `min(n−1, floor(uniform01()·n))` |
| `normal(μ,σ)` | Box-Muller: `u1 = 1 − uniform01()`, `u2 = uniform01()`, `μ + σ·sqrt(−2 ln u1)·cos(2π u2)`; não reaproveita o segundo valor |
| `escolha(probs)` | soma cumulativa comparada com `uniform01` |
| amostra sem reposição | Fisher-Yates parcial com `uniformInt` |

Distribuições:

| Lado | Campo | Distribuição |
|---|---|---|
| Pet | especie | cachorro .45, gato .35, coelho .08, roedor .07, equino .05 |
| Pet | raca | `<esp>_r0` com .5; `r1` a `r4` uniformes no restante |
| Pet | cor | 13 ids (`cor0` a `cor12`), uniforme |
| Pet | porte | cachorro uniforme P/M/G; gato, coelho e roedor P .8 / M .2; equino G |
| Pet | sexo | M/F, .5 cada |
| Pet | idade | `0.1 + 14·u²` (viés para jovens); ausente com .05 |
| Pet | castrado | true .6, false .3, null .1 |
| Pet | numVacinas | `uniformInt(5)` (0 a 4) |
| Pet | necessidadesEspeciais | .1 |
| Pet | sociavelPessoa | true .75, false .15, null .10 |
| Pet | sociavelAnimal | true .6, false .25, null .15 |
| Pet | lat/lon | lat −8.05 ± 0.3, lon −34.9 ± 0.3 (uniforme); status sempre Disponivel |
| Sonho | especies | curinga .2; senão 1 espécie com a mesma distribuição do pet |
| Sonho | racas | curinga .85; senão 1 raça da espécie escolhida |
| Sonho | cores | curinga .7; senão 1 ou 2 cores |
| Sonho | portes | curinga .3; senão 1 porte (.6) ou 2 portes adjacentes (.4) |
| Sonho | sexo | curinga .6 |
| Sonho | idade | curinga .3; senão min ~ U[0,8], max = min + U[1,6] |
| Sonho | castrado | Quero .4, TantoFaz .6 |
| Sonho | querVacinado | .5 |
| Sonho | aceitaNecessidades | false .6 |
| Sonho | raioKm | curinga .4; senão {5, 10, 20, 30} uniforme |
| Contexto | possuiCriancas | T .35 / F .55 / null .1 |
| Contexto | possuiAnimais | T .45 / F .45 / null .1 |
| Contexto | residencia | casa .45, apto .4, sítio .1, null .05 |
| Contexto | areaExterna | T .5 / F .4 / null .1 |
| Contexto | tempo | 4 níveis uniformes; null .1 |
| Contexto | experiencia | T .6 / F .3 / null .1 |
| Contexto | lat/lon | mesma distribuição do pet |

Reprodutibilidade: os streams inteiros e `uniform01` são idênticos entre plataformas. `log`/`cos` (Box-Muller) podem diferir no último ulp entre a libm da Apple e a glibc. Por isso a garantia de reprodução exata vale **por plataforma**; entre plataformas, podem aparecer raras inversões de rótulo perto de τ.

Tamanhos: pool de **1500 pets**; **600 usuários**, cada um com **20 pets** sorteados sem reposição. Total de **12 000 pares**. Quem especifica espécie recebe 16 dos 20 pets da espécie pedida e 4 das demais (Desvios §18). Usuários com espécie curinga recebem sorteio uniforme.

**Oráculo** (a "verdade escondida"; **não** é o modelo disfarçado). Ele usa pesos diferentes dos padrões **e** efeitos não lineares:

| Peso oculto `v_f` | ESP 4 · RACA .2 · COR 1 · PORTE 1.2 · SEXO .3 · IDADE 2.5 · CAST .5 · VAC 1.5 · NEC 1 · DIST 2 · CRI 1 · ANI 1 · ESPACO 1 · TEMPO 2.5 · EXP .5 |
|---|---|

| Multiplicador | Condição |
|---|---|
| ×0.2 | `possuiCriancas` e `sociavelPessoa == false` |
| ×0.3 | `possuiAnimais` e `sociavelAnimal == false` |
| ×0.1 | sonho especifica espécie e o pet não pertence a ela |
| ×0.4 | Apartamento, sem área externa, porte G e `cachorro` (interação) |
| ×0.6 | idade < 1 e tempo ≤ `poucas-horas` |

`U = (1 − Σ vδd / Σ vδ) · Π multiplicadores`. Quando `Σvδ = 0`, a base vale 1.
`τ` = mediana de U em todo o conjunto, calculada antes do ruído.
Rótulo: `y = [U + normal(0, 0.08) > τ]`. Depois, inverte 3% dos rótulos (`uniform01 < 0.03`).

### 4b. Refit com dados reais (futuro)

| Sinal | y | peso `s` |
|---|---|---|
| like | 1 | 1 |
| adoção concluída | 1 | 3 |
| mostrado no top e sem like na sessão (exige log de impressões, **inexistente hoje**) | 0 | 1 |

O servidor grava cada evento como uma linha TSV `y<TAB>s<TAB>x0..x14`, com as parciais já calculadas no momento da busca.
`match_train --real eventos.tsv` treina com sintético (s = 1) mais real (s multiplicado por 2).
Só faz o refit se houver ≥ 200 eventos, com ≥ 50 positivos e ≥ 50 negativos. O protocolo de avaliação é o mesmo da seção 5.

---

## 5. Avaliação

| Item | Decisão |
|---|---|
| Divisão | **por usuário** (os pares de um usuário ficam juntos): 70/15/15, ou seja 420/90/90 usuários. Embaralhamento com Fisher-Yates e seed 42 |
| Métricas (teste) | AUC (Mann-Whitney; empate vale 0.5); acurácia com p ≥ 0.5; log-loss; precision@5 por usuário (ordena por score decrescente e depois `petId`); Spearman (postos médios nos empates) e Kendall **tau-b** entre o score e U, por usuário, com a média entre usuários (usuários com variância zero ficam fora) |
| Teto | `AUC_teto = AUC(U, y)` no teste, ou seja, o oráculo sem ruído contra os rótulos com ruído |
| Qual score | as métricas da RL usam **`scoreExato`** (a mistura α que o usuário vê); `p` puro aparece em uma linha à parte. Acurácia e log-loss usam `p` |
| KNN na avaliação | P@5, Spearman e tau-b passam de ponta a ponta por `Matcher::rank` com **k = 10** sobre os 20 pets de cada usuário (pets fora do top-k ficam com score 0 para Spearman e tau-b). Também é reportada a variante "reordenar os 20" (k = 20), para comparar o ganho ou a perda do corte KNN. A AUC usa todos os pares (sem corte) |
| Baselines | B0: Gower sem pesos (todos os w = 1). B1: Gower com os pesos padrão. O score do baseline é `S` |
| Aceite | `AUC_RL ≥ 0.9·AUC_teto`; `AUC_RL ≥ AUC_B0 + 0.02`; `P@5_RL ≥ P@5_B0`; `tau-b médio ≥ 0.5`; mínimo absoluto `AUC_RL ≥ 0.75` |
| Honestidade | se algum critério falhar, `match_train` imprime FALHOU e mesmo assim grava o modelo. **É proibido ajustar o gerador ou o oráculo para passar** |
| Relatório | `match_train` imprime uma tabela com as métricas de RL, B0, B1 e teto, e grava as métricas no arquivo do modelo |

---

## 6. Layout do módulo C++

```
bicho-capiba-match/
  CMakeLists.txt            # raiz (o servidor adiciona o alvo dele)
  src/ml/CMakeLists.txt     # add_library(match_ml STATIC ...)
  src/ml/types.hpp          # enums, structs, Feature, kNumFeatures = 15, nomes
  src/ml/features.hpp/.cpp  # parciais, haversine, escalas
  src/ml/gower.hpp/.cpp
  src/ml/knn.hpp/.cpp
  src/ml/logreg.hpp/.cpp
  src/ml/rng.hpp/.cpp       # mt19937_64 + uniform01/normal/uniformInt próprios
  src/ml/synth.hpp/.cpp     # gerador + oráculo
  src/ml/metrics.hpp/.cpp
  src/ml/model_io.hpp/.cpp
  src/ml/matcher.hpp/.cpp   # fachada para o servidor
  src/ml/tools/train_main.cpp  # executável match_train
  tests/ml/mini_test.hpp    # micro framework: CHECK, CHECK_NEAR(a,b,eps), registro
  tests/ml/test_*.cpp       # um executável match_ml_tests; registrado no ctest
  models/match_model.txt    # gerado pelo match_train
```

Assinaturas principais (`namespace match`):

```cpp
enum class Porte { Pequeno = 0, Medio = 1, Grande = 2 };
enum class Sexo { M, F };
enum class Status { Disponivel, Adotado, Pendente };
enum class Preferencia { TantoFaz, Quero, NaoQuero };
enum class Residencia { Apartamento, Casa, Sitio };
enum class Tempo { FinsDeSemana = 0, PoucasHoras = 1, MeioPeriodo = 2, PeriodoIntegral = 3 };
enum Feature : std::size_t { ESPECIE, RACA, COR, PORTE, SEXO, IDADE, CASTRADO, VACINAS,
  NECESSIDADES, DISTANCIA, CRIANCAS, OUTROS_ANIMAIS, ESPACO, TEMPO, EXPERIENCIA };
constexpr std::size_t kNumFeatures = 15;
extern const std::array<const char*, kNumFeatures> kFeatureNames; // "ESPECIE", ...
using Vec = std::array<double, kNumFeatures>;

struct Pet { std::string id, especie, raca, cor; Porte porte; Sexo sexo;
  std::optional<double> idadeAnos; std::optional<bool> castrado, sociavelAnimal, sociavelPessoa;
  bool necessidadesEspeciais = false; int numVacinas = 0; Status status = Status::Disponivel;
  std::optional<double> lat, lon; };
struct DreamProfile { std::vector<std::string> especies; bool especieObrigatoria = false;
  std::vector<std::string> racas, cores; std::vector<Porte> portes; std::optional<Sexo> sexo;
  std::optional<double> idadeMin, idadeMax; Preferencia castrado = Preferencia::TantoFaz;
  bool querVacinado = false; bool aceitaNecessidadesEspeciais = true; std::optional<double> raioKm; };
struct UserContext { std::optional<bool> possuiCriancas, possuiAnimais, areaExterna, experienciaComAnimais;
  std::optional<Residencia> residencia; std::optional<Tempo> tempo; std::optional<double> lat, lon; };
struct MatchQuery { DreamProfile sonho; UserContext contexto; };
struct Partials { Vec d{}; std::array<bool, kNumFeatures> delta{}; };   // x_f = delta ? d : 0
struct MatchResult { std::string petId; int score; double scoreExato, probRL, similaridade,
  distanciaGower, pesoComparado; Partials parciais; Vec contribuicao; };
struct MatchConfig { std::size_t k = 20, limite = 10; double alpha = 0.7; };

// features
double haversineKm(double lat1, double lon1, double lat2, double lon2);
Partials computePartials(const Pet&, const MatchQuery&);
Vec toLrInput(const Partials&);
// gower
struct GowerResult { double distancia, pesoComparado; };
Vec defaultWeights();
GowerResult gower(const Partials&, const Vec& pesos);
// knn
struct Neighbor { std::size_t indicePet; Partials parciais; GowerResult g; };
bool passesHardFilters(const Pet&, const MatchQuery&);
std::vector<Neighbor> knnSelect(const std::vector<Pet>&, const MatchQuery&, const Vec& pesos, std::size_t k);
// logreg
struct TrainConfig { double lr = 0.5, lambda = 1e-3; int maxEpocas = 5000, paciencia = 200; double minMelhora = 1e-6; };
struct Sample { Vec x; int y; double peso = 1.0; };
class LogisticRegression { public:
  double predictProba(const Vec& x) const;
  double loss(const std::vector<Sample>&, bool comL2) const;
  void gradientStep(const std::vector<Sample>&, double lr, double lambda);   // um passo; usado nos testes
  int fit(const std::vector<Sample>& treino, const std::vector<Sample>& val, const TrainConfig&); // retorna as épocas
  Vec theta{}; double bias = 0.0; };
Vec weightsFromTheta(const Vec& theta);   // max(0.05, -theta)
// rng / synth
class Rng { public: explicit Rng(std::uint64_t seed); double uniform01(); std::size_t uniformInt(std::size_t n);
  double normal(double mu, double sigma); std::size_t choice(const std::vector<double>& probs); };
struct SynthConfig { std::uint64_t seed = 42; std::size_t nPets = 1500, nUsuarios = 600, petsPorUsuario = 20;
  double ruido = 0.08, taxaInversao = 0.03; };
struct SynthPair { std::size_t usuario; std::string petId; Vec x; double oraculo; int y; };
std::vector<SynthPair> generateDataset(const SynthConfig&);
double oracleScore(const Pet&, const MatchQuery&);
// metrics
double auc(const std::vector<double>& s, const std::vector<int>& y);
double accuracy(const std::vector<double>& p, const std::vector<int>& y, double limiar = 0.5);
double logLoss(const std::vector<double>& p, const std::vector<int>& y);
double precisionAtK(const std::vector<double>& s, const std::vector<int>& y, const std::vector<std::string>& ids, std::size_t k);
double spearman(const std::vector<double>& a, const std::vector<double>& b);
double kendallTauB(const std::vector<double>& a, const std::vector<double>& b);
// model_io
struct Model { int versao = 1; Vec theta{}; double bias = 0; Vec pesos = defaultWeights(); double alpha = 0.7;
  std::size_t k = 20; bool treinado = false; std::map<std::string, double> metricas; };
bool saveModel(const Model&, const std::string& path, std::string* erro);
bool loadModel(const std::string& path, Model* saida, std::string* erro);
// matcher
class Matcher { public:
  Matcher();                                    // modelo padrão (treinado = false)
  bool load(const std::string& path, std::string* erro);   // em falha, mantém o modelo atual
  std::vector<MatchResult> rank(const std::vector<Pet>&, const MatchQuery&, std::optional<MatchConfig> cfg = std::nullopt) const; // nullopt = {model.k, 10, model.alpha}
  const Model& model() const; };
```

**Validação antes de qualquer trabalho** (regra "cheapest check first"). `rank` valida a consulta inteira **antes** de calcular qualquer parcial e lança `std::invalid_argument` (o servidor responde 400) quando:

- `idadeMin < 0`
- `idadeMin > idadeMax`
- `raioKm < 0`
- lat fora de [−90, 90] ou lon fora de [−180, 180]
- `k == 0` ou `limite == 0`
- `alpha` fora de [0, 1]

Também valida **todos** os pets antes do laço: `id` não vazio e `numVacinas ≥ 0`.

**Arquivo do modelo** (texto, uma chave por linha, `#` é comentário):

```
# bicho-capiba match model
versao 1
features ESPECIE RACA COR PORTE SEXO IDADE CASTRADO VACINAS NECESSIDADES DISTANCIA CRIANCAS OUTROS_ANIMAIS ESPACO TEMPO EXPERIENCIA
bias -0.1234
theta ESPECIE -2.1
...                       (15 linhas theta, na ordem do enum)
peso ESPECIE 2.1
...                       (15 linhas peso)
alpha 0.7
k 20
seed 42
metrica auc_teste 0.91    (0 ou mais linhas)
```

Regras de escrita e leitura:

- Escrita com `imbue(std::locale::classic())` e `setprecision(std::numeric_limits<double>::max_digits10)`.
- A leitura faz parse do arquivo **inteiro** para um `Model` temporário e valida tudo antes de trocar o modelo em memória:
  - versão == 1;
  - a linha `features` é idêntica a `kFeatureNames`;
  - as 15 linhas de theta e as 15 de peso estão presentes e são finitas;
  - os pesos são ≥ 0;
  - alpha está em [0, 1] e k ≥ 1.

  Se qualquer item falhar, retorna `false` com a mensagem e o modelo atual continua.
- Na leitura, todo número passa por `std::istringstream` com `imbue(std::locale::classic())`. Não usar `stod`/`strtod` (dependem do locale global) nem `from_chars` para double (o suporte em libc++/Apple não é confiável).
- Chaves desconhecidas são ignoradas.
- Concorrência: `Matcher::load` não é seguro durante um `rank`. Carregar uma vez na inicialização, ou trocar o modelo de forma atômica (por exemplo com `shared_ptr<const Model>`); quem decide é o servidor.

**Build:** CMake ≥ 3.14, `CMAKE_CXX_STANDARD 17`, `CMAKE_CXX_STANDARD_REQUIRED ON`, flags `-Wall -Wextra -Wpedantic`.

- Alvos: `match_ml` (STATIC, gera `libmatch_ml.a`, com `target_include_directories(match_ml PUBLIC src)`), `match_train` e `match_ml_tests` (`enable_testing()` + `add_test`).
- O servidor faz `target_link_libraries(server PRIVATE match_ml)` e inclui `"ml/matcher.hpp"`.
- Nenhum header de `src/ml` inclui algo de fora da biblioteca padrão.

---

## 7. Testes unitários (valores conferidos com um script Python)

Tolerância padrão: `CHECK_NEAR(…, 1e-6)`.

| Arquivo | Caso | Esperado |
|---|---|---|
| test_gower | **G1**. Pet: cachorro, porte M, idade 4, castrado true. Sonho: especies {cachorro}, portes {P}, idade [1,3], castrado Quero; resto curinga; contexto vazio. Pesos padrão | parciais: ESP 0, PORTE 0.5, IDADE 1/15 = 0.0666667, CAST 0; D = 1.1/7.5 = **0.1466667**, S = **0.8533333**, pesoComparado = 7.5 |
| test_gower | G1 com todos os pesos = 1 | D = **0.1416667** |
| test_gower | G1 com `castrado = nullopt` | δ_CAST = 0, D = 1.1/6.5 = **0.1692308** |
| test_gower | sonho e contexto todos curinga | D = 0, pesoComparado = 0 |
| test_features | **G2**. Contexto: possuiCriancas T, Apartamento, areaExterna F, tempo PoucasHoras. Pet: cachorro, G, idade 0.5, sociavelPessoa F, sem necessidades. Sonho curinga | CRIANCAS 1, ESPACO 2/3, TEMPO 1/3 (necTempo 2); OUTROS_ANIMAIS e EXPERIENCIA com δ = 0; D (pesos padrão) = **0.7435897** |
| test_features | haversine (−8.05, −34.9) → (−8.05, −34.8) | **11.009924 km** (eps 1e-4) |
| test_features | o mesmo par com raioKm = 5 | d_DIST = **0.1201985** |
| test_features | equino × Casa com área | ESPACO = (3−2)/3 = 0.3333333 |
| test_features | `chacara` não chega ao ML; `Sitio` dá espaço 3 com porte G | ESPACO = 0 |
| test_knn | 3 pets na entrada [id "b", id "a", id "c"]: "a" e "b" idênticos ao pet de G1 (D = 0.1466667); "c" igual, mas com status Adotado; sonho de G1 | ordem ["a", "b"]; "c" excluído |
| test_knn | especieObrigatoria com {gato} e 2 cães + 1 gato | só o gato |
| test_knn | k = 1 com 3 candidatos | tamanho 1 |
| test_logreg | dados {(x=0,y=0), (x=1,y=1)} em 1 dimensão (os outros 14 x = 0), θ = 0, b = 0 | loss inicial = **0.6931472** (ln 2); ∇θ = **−0.25**, ∂b = **0** |
| test_logreg | 1 passo, lr = 1, λ = 0 | θ = **0.25**, b = 0, loss = **0.6345433** |
| test_logreg | 2 passos, lr = 1, λ = 0.1 | depois do 1º: θ 0.25, loss com L2 **0.6376683**; depois do 2º: θ **0.4439117**, b **−0.0310883**, loss com L2 **0.6026592** |
| test_logreg | o mesmo 1D, lr = 0.5, λ = 1e-3, `gradientStep` chamado 5000 vezes em laço (sem `fit`) | só desigualdades: θ > 5, p(1) > 0.95, p(0) < 0.05 (referência: θ ≈ 8.19, p(1) ≈ 0.984) |
| test_logreg | 2D separável: (0,0), (.2,.1), (.1,.3) → 0; (1,1), (.9,.8), (.8,1) → 1; mesma configuração | acurácia 1.0, θ_0 > 0 e θ_1 > 0 (referência: p entre 0.003 e 0.995) |
| test_logreg | `weightsFromTheta({−2, +1, 0, …})` | {2, 0.05, 0.05, …} |
| test_logreg | sigmoid(±800) | finito, sem NaN |
| test_metrics | auc s = [.1, .4, .35, .8], y = [0, 0, 1, 1] | **0.75** |
| test_metrics | auc com empate: s = [.1, .4, .4, .8], y = [0, 0, 1, 1] | **0.875** |
| test_metrics | spearman e kendallTauB [1,2,3] × [1,3,2] | **0.5** e **0.3333333** |
| test_metrics | com empates: [1,2,2,3] × [1,2,3,3] | spearman **0.8333333**, tau-b **0.8** |
| test_metrics | precisionAtK s = [.9, .8, .7, .6], y = [1, 0, 1, 1], k = 2 | **0.5** |
| test_metrics | score final com p = 0.8, S = 0.6, α = 0.7 | **74** |
| test_model_io | save → load de um modelo com valores irracionais (π/7, …) | igualdade exata dos `double` |
| test_model_io | arquivo com uma linha theta faltando / versão 2 / feature trocada | `false`; o Matcher mantém o modelo anterior |
| test_synth | `generateDataset` duas vezes com seed 42 | vetores idênticos (x, y e oráculo) |
| test_synth | taxa de positivos | dentro de [0.45, 0.55] (CHECK normal; medido ≈0,464 depois do Desvios §18. Era XFAIL, ver Desvios 16-17) |
| test_synth | `Rng(42)`: 10⁵ amostras de `uniform01` | média 0.5 ± 0.01; `normal(0,1)`: média ± 0.02, dp 1 ± 0.02 |
| test_matcher | consulta com idadeMin > idadeMax | lança `invalid_argument` antes de qualquer cálculo |
| test_matcher | ordenação | scores não crescentes; empate ordenado por maior pesoComparado e depois petId |
| test_regression_ranking | modelo real do repo (`MATCH_MODEL_PATH` ou `<repo>/models/match_model.txt`), ordem relativa com margem sobre o `score` inteiro | (a) apto sem área e sem experiência: gato P ≥ cão G + 8 e ≥ equino + 8; (b) com crianças: cão sociável ≥ cão não sociável + 8; (c) pediu G: cão G ≥ cão P + 5; (d) sem experiência, tempo que não pesa: sem necessidades ≥ com necessidades + 5; (e) match perfeito ≥ 98 |

---

## 8. Explicando para a turma

> Imagine que você descreve seu pet dos sonhos: "um cachorro pequeno, jovem e castrado".
>
> 1. **Gower** é a régua. Ela compara o seu pedido com cada pet, campo por campo, e devolve uma nota de distância entre 0 (igualzinho) e 1 (nada a ver). A vantagem é que ela sabe comparar coisas diferentes: texto (espécie), número (idade) e sim/não (castrado). Se você disse "tanto faz" para a cor, a cor nem entra na conta.
> 2. **KNN** é a peneira. Com as distâncias calculadas, ele separa os k pets mais próximos do seu pedido, os "vizinhos" do seu pet ideal. Antes disso, já tira quem não está disponível.
> 3. **Regressão Logística** é a juíza. Ela aprendeu, com milhares de exemplos simulados, quanto cada característica pesa. Por exemplo, "não gosta de criança" pesa muito mais que "cor diferente". Ela transforma tudo em uma chance de dar certo, e é daí que sai o "92% compatível".
>
> E as três se ajudam: a régua (com pesos definidos à mão, seção 2) escolhe e ordena os vizinhos, e a juíza dá a nota final junto com ela. Tentamos fazer os pesos da juíza voltarem para a régua, mas medimos que isso apagava campos importantes, como experiência com animais (Desvios §22), e desistimos.
>
> Por que dados simulados? Porque ainda não temos histórico de adoções. Criamos regras realistas (com um pouco de "bagunça" aleatória), treinamos com elas e conferimos se o modelo bate as regras simples. Quando o app tiver curtidas e adoções de verdade, é só treinar de novo com elas.

---

## Desvios (registrados pelo implementador da ML)

Escolhas mínimas onde o plano estava ambíguo ou incompleto. As regras do gerador/oráculo (itens 6–9) foram congeladas **antes** da primeira execução do `match_train`.

**API (tudo aditivo; nomes e ordem dos campos da seção 6 preservados):**

1. `LogisticRegression::loss(amostras, comL2, double lambda = 1e-3)`: a assinatura do plano não diz de onde vem o λ do termo L2, e o teste "2 passos, λ = 0.1" precisa dele.
2. Adicionados `double sigmoid(double z)` (σ estável) e `LogisticRegression::gradient(amostras, lambda, Vec* gTheta, double* gBias) const`. O `gradientStep` usa o `gradient`.
3. `Model` ganhou `std::uint64_t seed = 42` no fim da struct (o arquivo tem a linha `seed`). `loadModel` com sucesso marca `treinado = true`. Chaves obrigatórias: `versao`, `features`, `bias`, as 15 `theta` e as 15 `peso` (duplicadas = erro). `alpha`, `k` e `seed` são opcionais e usam os padrões.
4. `explicit Matcher(Model)`: usado pelo `match_train` para avaliar B0/B1 pelo mesmo caminho e nos testes. `rank` usa sempre `model().pesos`. Como o `Model` padrão tem `defaultWeights()`, o modo "sem modelo" fica idêntico ao plano.
5. Helpers em `matcher.hpp`: `blendScore(p, S, alpha)` e `toScore(scoreExato)`. `toScore` faz clamp em [0,1] e trata NaN como 0.
6. `synth`: `SynthData generateSynth(cfg)` devolve pets, consultas, os índices dos pets de cada usuário, os pares e o τ. `generateDataset` devolve `generateSynth(cfg).pairs`. `Rng` ganhou `shuffle(vector<size_t>&)` e `sampleWithoutReplacement(n, m)`, ambos com Fisher-Yates "para frente": `j = i + uniformInt(n − i)`.

**Gerador e oráculo:**

7. Ordem de consumo do RNG (`Rng(seed)`): primeiro os 1500 pets, campo a campo na ordem da tabela 4a. Depois, para cada usuário, sonho → contexto → 20 pets sem reposição. Depois, para cada par na ordem (usuário, pet sorteado): `normal(0, ruido)` e em seguida `uniform01()` da inversão. A idade do pet sorteia primeiro "ausente" (`u < .05`) e depois `0.1 + 14·u²`. Ids dos pets: `p0000`…`p1499`. `especieObrigatoria = false` no sintético.
8. Sonho: quando `especies` é curinga e `racas` não é, sorteia uma espécie com a distribuição do pet só para escolher a raça. A raça usa a mesma distribuição do pet (`r0` = .5). Cores: 1 ou 2 (.5 cada), distintas. Dois portes adjacentes: {P,M} ou {M,G} (.5 cada). Sexo especificado: M/F .5. Idade: `min = 8u`, `max = min + 1 + 5u`. lat/lon do pet: `centro + (2u − 1)·0.3`.
9. τ = mediana de U. Com contagem par, é a média dos dois valores centrais. O multiplicador do apartamento usa "sem área externa" = `areaExterna != true` (nulo conta como false, como na escala de espaço).

**Validação e números:**

10. Um valor não finito em `idadeAnos`, `lat` ou `lon` do pet é tratado como **ausente** (`δ = 0`) e **não** lança exceção: um pet ruim no catálogo não pode derrubar todos os `/match`. Do lado da consulta, NaN em `idadeMin`, `idadeMax`, `raioKm`, `lat` ou `lon` lança `invalid_argument`, porque as comparações são escritas de forma segura contra NaN.
11. `auc` devolve NaN se faltar uma das classes. `spearman` e `kendallTauB` devolvem NaN com variância zero ou n < 2, e quem chama ignora esses usuários na média. `precisionAtK` divide por `min(k, n)`.
12. O balanceamento `s_i = N/(2·N_classe)` é aplicado no `match_train` (não dentro do `fit`). `fit` zera θ e b no início. Se `val` vier vazio, usa a perda de treino para a parada antecipada.
13. Avaliação: a divisão por usuário usa um `Rng(seed)` novo, separado do gerador. B0 e B1 também passam por `Matcher::rank` com k = 10 (modelo não treinado com pesos 1 ou padrão) para P@5, Spearman e tau-b. O P@5 do teto usa U sobre os 20 pets.
14. CMake: `project`, `CMAKE_CXX_STANDARD` e `enable_testing` só no modo standalone. Os warnings (`-Wall -Wextra -Wpedantic`) são `PRIVATE` nos alvos da ML nos dois modos, e o C++17 se propaga com `target_compile_features(match_ml PUBLIC cxx_std_17)`.
15. `raca` e `cor` são comparadas como strings por igualdade (o servidor passa o nome normalizado, não um id).
16. **Defeito do plano (achado ao gerar os dados, antes da primeira execução do `match_train`; gerador e oráculo NÃO alterados).** A expectativa do §7 "taxa de positivos dentro de [0.45, 0.55]" e a frase do §4 "a mediana como limiar (≈50/50)" são inalcançáveis com o oráculo do §4a como está escrito. Medido com seed 42: 53,5% dos pares têm espécie especificada e divergente (multiplicador ×0.1), então τ = 0,0656 cai dentro de um aglomerado de U ≈ 0,02–0,07. Com ruído σ = 0,08, P(y=1 | U<τ) = 0,407 e P(y=1 | U>τ) = 0,923, e a taxa total fica em **0,665**. O teste continua com o intervalo do plano, marcado como `CHECK_XFAIL` (falha esperada, não derruba a suíte; um XPASS derruba). Corrigir o intervalo ou o oráculo é decisão do dono do plano. **Superado pelo §18:** com a amostragem alinhada com o uso, τ = 0,7499 e a taxa fica em 0,464. O teste virou um `CHECK` normal, sem mudar o oráculo nem o intervalo.
17. Consequência do item 16: a taxa de positivos do treino sai de [0.4, 0.6], então o balanceamento `s_i = N/(2·N_classe)` é ativado. Para que a parada antecipada avalie o mesmo objetivo do treino, a validação recebe o mesmo esquema de pesos, calculado com as contagens de classe da própria validação. Decidido antes da primeira execução do `match_train`. Acurácia e log-loss de teste são reportadas sem recalibração. **Superado pelo §18:** a taxa no treino é 0,4686, e o balanceamento (e o esquema da validação) não é mais ativado com seed 42. O código continua lá para outros seeds e para o refit real.

**Correções de qualidade do ranking (QA, 2026-11-25):**

18. **Amostragem de candidatos: alinha o treino com o uso.** Defeito medido no modelo anterior: os 20 pets de cada usuário eram sorteados do pool inteiro, então ~54% dos pares eram de espécie divergente. Os rótulos ficavam dominados por "a espécie bate?" (entre pares da mesma espécie, 95% eram positivos) e a RL aprendeu quase só ESPECIE/CRIANCAS/OUTROS_ANIMAIS/TEMPO; os outros θ ficaram em |θ| ≤ 0,22. Como esses θ voltam para o Gower (§4), porte, espaço e experiência quase não pesavam em nenhum dos dois termos do score. No uso real, quem pede uma espécie recebe do KNN quase só pets daquela espécie, então os pares de treino não pareciam com os de serviço. **Mudança:** quando o sonho especifica espécie (`especies` não vazio), os `petsPorUsuario` candidatos vêm `round(0,8·petsPorUsuario)` (= 16 de 20) das espécies pedidas e o resto (4) das demais (constante `kFracaoMesmaEspecie = 0.8` em `synth.cpp`). Se um grupo não tiver pets suficientes, o outro completa, e o total continua `min(petsPorUsuario, nPets)`. Usuários com espécie curinga continuam com o sorteio uniforme do pool inteiro. Ordem de consumo do RNG por usuário (substitui o "20 pets sem reposição" do item 7 para quem tem espécie): sonho → contexto → Fisher-Yates parcial sobre a lista de índices da(s) espécie(s) pedida(s) (em ordem crescente de índice) → Fisher-Yates parcial sobre a lista dos demais. Em `petsDoUsuario`, os pets da espécie vêm primeiro. Só o `Rng` do projeto, sem `<random>`.
    **Por que não é ajuste para passar:** o aceite já passava antes da mudança. A fração 0,8 foi fixada (e este item escrito) antes de rodar o `match_train` com ela. Os pesos do oráculo, os multiplicadores, o ruído, a taxa de inversão, a regra de τ (mediana de U no conjunto, recalculada: muda sozinha porque o conjunto muda), os critérios de aceite e as distribuições dos campos de pet/sonho/contexto **não** mudaram. Só a população de pares avaliados ficou parecida com a que o KNN serve. Os 20% de espécies divergentes ficam para a RL continuar aprendendo que espécie errada é ruim.
19. **Filtro rígido de necessidades especiais (regra de produto, separada do score).** Com `aceitaNecessidadesEspeciais == false`, `passesHardFilters` exclui pets com `necessidadesEspeciais`, do mesmo jeito que `especieObrigatoria` (§3). Antes, um pet recusado explicitamente aparecia com score 81. A feature NECESSIDADES continua igual em `computePartials`, no treino e no oráculo. Efeito colateral conhecido: no serviço, quando ela está ativa (`aceita == false`), o pet com necessidades já foi filtrado, então ela só aparece com d = 0 e o θ dela não muda nenhum score servido. A avaliação ponta a ponta (`evalRank`) passa por `rank` e agora também exclui esses pets (ficam com score 0 em Spearman/tau-b) para RL, B0 e B1.
20. **Desempate da reordenação final.** O `stable_sort` do `Matcher::rank` usava `scoreExato` e depois `petId`, e perdia o desempate do KNN. Agora é: `scoreExato` decrescente → `pesoComparado` decrescente (mais campos comparados = mais evidência) → `petId` crescente. É o mesmo critério do KNN (§3).
21. **Teto do score (reescala de p).** Mesmo com match perfeito (x = 0), p = σ(b) ≈ 0,92: os rótulos do sintético têm ruído e 3% de inversão, então a RL nunca dá certeza. O score ficava travado em `round(100·(0,7·0,92 + 0,3·1)) = 95`. **Mudança:** o termo da RL no score passa a ser `p̃ = min(1, p / pMax)`, onde `pMax` é o maior p da RL nas amostras de treino. A reescala é monotônica e por isso não muda a ordem por p. O valor é gravado no modelo como a chave opcional `p_max`, validada em (0, 1]. Quando a chave falta, vale 1, e modelos antigos dão exatamente os scores antigos. Fórmula servida: `scoreExato = α·p̃ + (1−α)·S`. `probRL` continua sendo o p cru, então no JSON `scoreExato ≠ α·probRL + (1−α)·S` quando `pMax < 1`. Acurácia e log-loss continuam usando o p cru, e a AUC "RL(score)" usa o score servido.
22. **Fallback (i): pesos padrão no termo Gower/KNN.** Gatilho medido depois dos itens 18-21. O critério (d) do QA pede que, para usuário sem experiência, o pet com necessidades especiais perca ≥ 5 pontos para o mesmo pet sem necessidades. Ele falha num contexto em que o tempo não pesa (MeioPeriodo ou PeriodoIntegral): gap de 2 pontos. Mesmo com o item 18, o θ de EXPERIENCIA só foi de −0,145 para −0,175: para essa feature o defeito original continua. Com os pesos aprendidos, EXPERIENCIA sozinha tira no máximo ≈ 3 pontos de S (0,175 / (1,76 + 3,76 + 0,175)) e ≈ 1,4 do termo de p, então baixar o α (fallback ii) não resolve. Candidato: `model.pesos = defaultWeights()` (os pesos da §2) para o Gower e o KNN, mantendo a RL treinada no termo p. Regra fixada antes de medir: adotar só se o aceite (§5) e os critérios (a) a (e) passarem. Se o aceite falhar, fica o modelo com pesos aprendidos, e o (d) é reportado como falha.
    **Resultado (seed 42): adotado.** O aceite passou nos 5 critérios. Os gaps de (a) a (e) ficaram em 22/52, 50, 13, 10/10/14 e 100. Custo medido em relação aos pesos aprendidos (itens 18-21): AUC(score) 0,9114 → 0,9102, P@5 (k=10) 0,8467 → 0,8378, tau-b (k=10) 0,8049 → 0,7725. A RL continua treinada e decide o termo p (α = 0,7). O que mudou é só a régua do Gower/KNN, que deixou de herdar os θ. Os pesos padrão são uma escolha de produto (§2), não ajustada ao oráculo: são os mesmos de antes e também os do baseline B1.
