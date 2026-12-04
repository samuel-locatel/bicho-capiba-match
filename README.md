# bicho-capiba-match

Servidor de compatibilidade da feature **Meu Pet dos Sonhos** do Bicho Capiba.
O usuário descreve o pet que deseja; o servidor devolve os pets do catálogo ordenados por compatibilidade (0 a 100%).

Trabalho integrado de **Machine Learning**, **Programação Avançada (C++)** e **Empreendedorismo**.

| Disciplina | O que entrega |
|---|---|
| Machine Learning | Gower + KNN + Regressão Logística, treinados em C++ puro (`src/ml`). Justificativa da escolha em `docs/DECISAO-ALGORITMOS.md` |
| Programação Avançada | Servidor HTTP/1.1 feito do zero com sockets POSIX: parser, rotas, JSON, CORS, pool de threads (`src/server`) |
| Empreendedorismo | Feature de produto do Bicho Capiba: reduz a fricção de achar o pet certo e aumenta a chance de adoção bem-sucedida |

## Como rodar

Requisitos: CMake 3.20+, compilador C++17 (clang/gcc), Node 18+ (só para o front).

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j
ctest --test-dir build --output-on-failure        # rodar da raiz do repo
build/match_server --catalog data/catalog.demo.json   # http://127.0.0.1:8080
```

Para treinar de novo: `build/src/ml/match_train --seed 42` (grava `models/match_model.txt`).

Front: no repo `bicho-capiba`, `NEXT_PUBLIC_MATCH_API_URL=http://localhost:8080 npm run dev` e abra `/meu-pet-dos-sonhos`. As fotos do catálogo demo vêm de `public/demo-pets/` do front (`http://localhost:3000`), então o front precisa estar de pé.

## Endpoints

Envelope igual ao do back: `{ "status": "OK", "result": {...}, "error": null }`. Contrato completo: `docs/PLANO-SERVIDOR.md` seção 2.

| Método e caminho | Para que serve |
|---|---|
| `GET /health` | estado, número de pets, se o modelo foi treinado |
| `GET /pets?especie=&limite=&offset=` | catálogo carregado |
| `GET /pets/:id` | um pet |
| `POST /match` | corpo `{ "sonho": {...}, "contexto": {...}, "limite": 10 }`; devolve `resultados[]` com `pet`, `score`, `detalhes` |
| `GET /model` | pesos aprendidos (para a demo) |
| `POST /catalog/reload` | recarrega o snapshot sem derrubar o servidor |

Exemplo:

```bash
curl -s localhost:8080/match -H 'Content-Type: application/json' -d '{
  "sonho": { "especies": ["Cachorro"], "portes": ["Pequeno"], "idadeMin": 1, "idadeMax": 4, "castrado": "Quero" },
  "contexto": { "possuiCriancas": true, "tipoResidencia": "apartamento" },
  "limite": 5 }'
```

## Como o algoritmo funciona (resumo para a apresentação)

1. **Gower** é a régua: compara o pedido com cada pet campo a campo (texto, número, sim/não). Campo marcado "tanto faz" não entra na conta.
2. **KNN** é a peneira: fica com os pets mais próximos, depois de tirar quem não está disponível.
3. **Regressão Logística** é a juíza: aprendeu com exemplos a chance de dar certo. O "92% compatível" é 70% dela + 30% da régua.

Detalhes e limitações: `docs/PLANO-ML.md` e `docs/DECISAO-ALGORITMOS.md`.

**Limitações:** o modelo foi treinado com dados *sintéticos* (regras escritas por nós, com ruído). As métricas (AUC 0,91) medem o quanto ele recupera essas regras, não a satisfação de adotantes reais. Lista completa em `docs/DECISAO-ALGORITMOS.md`.

## Roteiro de demo

Com o servidor rodando no catálogo demo, na tela `/meu-pet-dos-sonhos` (cenários conferidos no servidor):

| # | O que marcar | O que mostrar |
|---|---|---|
| 1 | Cachorro, porte Pequeno | Nina (não se dá com pessoas) aparece com 100% |
| 2 | Mesma busca, crianças Sim | Nina cai para 47% e vai para o fim da lista |
| 3 | Mesmo estado, desmarcar "Aceito pets com necessidades especiais" | Bidu some da lista (regra de produto) |
| 4 | Limpar; Equino; Apartamento; experiência Não | O melhor equino fica em 62%, mesmo sendo a espécie pedida |
| 5 | `curl localhost:8080/model` | `theta` é o peso aprendido pela regressão; `peso` é o peso do Gower, definido por nós |

Busca com quase nada preenchido dá 100% para vários pets: não há o que diferenciar.

## Observações

- Servidor só em `127.0.0.1`: é demo local, não foi preparado para publicação.
- As fotos de `public/demo-pets/` são só de demonstração; fontes e licenças em `CREDITS.md` da mesma pasta. Troque as de origem sem licença registrada antes de publicar.
- Estrutura de arquivos: `filemap.md`.
