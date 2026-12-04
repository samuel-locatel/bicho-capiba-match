# filemap

Raiz
- CMakeLists.txt — alvos: bc_server_core, match_server, server_unit_tests, server_integration_tests; inclui src/ml
- CLAUDE.md — comandos e convenções (curto)
- README.md — como rodar, endpoints, roteiro de demo

docs/
- DECISAO-ALGORITMOS.md — por que Gower + KNN + Regressão Logística (e não SVM/Naive Bayes). Tocar ao mudar o algoritmo
- PLANO-ML.md — especificação do ML (features, Gower, KNN, RL, sintético, avaliação) + apêndice Desvios
- PLANO-SERVIDOR.md — especificação do servidor (parser, rotas, JSON, CORS, endpoints) + apêndice Desvios

src/ml/ — biblioteca `match_ml` (namespace match, só STL, sem HTTP/JSON)
- types.hpp — enums, structs (Pet, DreamProfile, UserContext, MatchResult), 15 features
- features.cpp — distâncias parciais por campo, haversine
- gower.cpp — distância de Gower ponderada
- knn.cpp — filtros rígidos + k vizinhos mais próximos
- logreg.cpp — regressão logística (treino, predição, pesos→Gower)
- rng.cpp — RNG portátil (mt19937_64 + uniform01/normal/escolha à mão)
- synth.cpp — gerador de dados sintéticos + oráculo escondido
- metrics.cpp — AUC, acurácia, log-loss, precision@k, Spearman, Kendall
- model_io.cpp — salvar/carregar `models/match_model.txt`
- matcher.cpp — fachada `Matcher::rank` (valida tudo antes de calcular)
- tools/train_main.cpp — executável `match_train`

src/server/ — servidor HTTP do zero (namespaces bc::net, bc::http, bc::json, bc::app)
- main.cpp — startup, sinais, laço de accept
- net/ — Fd (RAII), Socket (listener/accept/recv/send), ThreadPool (fila limitada), SignalPipe (SIGINT)
- http/ — Parser (HTTP/1.1 estrito), Request/Response, Router (404/405, :params), Middleware (log, CORS, erros), Connection
- json/ — parser e serializador JSON do zero
- app/ — Config, Catalog (snapshot + shared_mutex), Validation (/match), Normalize, MlAdapter (JSON⇄ML), Handlers (endpoints), Logger

tests/
- ml/ — mini_test.hpp + um test_*.cpp por módulo do ML (executável match_ml_tests); test_regression_ranking.cpp garante a ordem do ranking em casos reais
- harness/ — Test.hpp/main.cpp, harness do servidor
- unit/ — parser, router, json, cors, validation, catalog, config, handlers, catálogo demo
- integration/ — sobe o binário e fala por socket cru: server, fuzz, load
- fixtures/ — catálogos de teste (5 pets, inválido, com adotado, vazio...) e back_api/ (respostas gravadas do back)

data/
- catalog.json — 5 pets do seed do back
- catalog.demo.json — 32 pets fictícios com fotos (public/demo-pets do front)

models/
- match_model.txt — modelo treinado (gerado por match_train, seed 42)

scripts/
- export-catalog.mjs — gera o snapshot a partir do back local (Node 18+); export-catalog.test.mjs testa
- smoke.sh — curls de demonstração
