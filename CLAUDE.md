# bicho-capiba-match

Feature "Meu Pet dos Sonhos" do Bicho Capiba: ranking de compatibilidade (Gower + KNN + Regressão Logística) servido por um servidor HTTP escrito do zero. Tudo em C++17, só biblioteca padrão e sockets POSIX.

## Comandos (build fora da árvore: `build/` não é versionado)
- Build: `cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j`
- Testes: `ctest --test-dir build --output-on-failure` (rodar a partir da raiz do repo: os testes usam caminhos relativos)
- Sanitizers: `-DBC_SANITIZE=ON` (ASan+UBSan) ou `-DBC_TSAN=ON` (não juntos)
- Treinar: `build/src/ml/match_train --seed 42` grava `models/match_model.txt`
- Rodar: `build/match_server --catalog data/catalog.demo.json` (porta 8080, só 127.0.0.1)

## Convenções que não são óbvias
- Validar tudo antes do primeiro efeito colateral (regra do dono): barato primeiro, nunca validar dentro de loop que já trabalha.
- `src/ml` não conhece HTTP nem JSON; o servidor só usa a fachada `match::Matcher` (`rank` é const e reentrante, sem lock).
- Sem RNG da `<random>` (distribuições/shuffle mudam entre libc++ e libstdc++): usar `src/ml/rng`.
- Nunca ajustar gerador/oráculo sintético para passar nos critérios de aceite (PLANO-ML §5). O Gower usa `defaultWeights()`, não os pesos aprendidos (Desvios 22).
- Raça e cor chegam ao ML como nome normalizado (minúsculas, sem acento), não como id.
- Esta máquina tem um processo alheio esgotando portas efêmeras: se `connect` falhar com "Can't assign requested address", use `curl --local-port 30000-33000`.

## Mapa
Ver `filemap.md`. Decisões e planos em `docs/` (`DECISAO-ALGORITMOS.md`, `PLANO-ML.md`, `PLANO-SERVIDOR.md`, ambos com apêndice "Desvios").
