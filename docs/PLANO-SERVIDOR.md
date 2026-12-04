# Plano — Servidor HTTP em C++ ("Meu Pet dos Sonhos")

Escopo: servidor HTTP/1.1 feito do zero em **C++17 + sockets POSIX** (sem Boost.Asio, cpp-httplib, crow, nlohmann etc.). Ele faz a ponte entre a lib de ML `libmatch_ml` (planejada à parte) e o front Next do bicho-capiba. Roda em macOS (dev) e Linux.

> Regra de ouro do projeto: **validar tudo antes do primeiro efeito colateral**. A ordem é sempre memória → validação local → leitura de arquivo/índice → ML/escrita. Nunca se valida um item dentro de um loop que já está fazendo trabalho caro.

---

## 0. Decisões-chave (resumo)

| Tema | Decisão | Motivo |
|---|---|---|
| Origem do catálogo | **Snapshot `data/catalog.json` + `POST /catalog/reload`** | `GET /api/animals` (lista) não devolve `castrado`, `sociavelAnimal`, `sociavelPessoa`, `necessidadesEspeciais` nem `cor`, que são metade das features do Gower. Puxar do back exigiria um cliente HTTP **e TLS** (o back no Render é https), ou seja, um segundo projeto do zero. |
| Quem gera o snapshot | Script Node `scripts/export-catalog.mjs` (ferramenta, fora do binário C++) que chama `GET /api/animals` (para pegar os uuids) e depois `GET /api/animals/:uuid` (que traz todas as colunas e a cor). Também versionamos um `data/catalog.json` escrito à mão com os 5 pets do seed. | Simples, determinístico, fácil de testar. |
| Concorrência | **Pool fixo de threads + fila limitada**. Quando a fila enche, responde `503` | Recursos limitados e previsíveis. É conteúdo clássico de C++ (mutex, condition_variable, RAII). |
| Keep-alive | **Não.** Sempre `Connection: close`, uma requisição por conexão | Conexão ociosa em keep-alive prenderia uma thread do pool. O browser e o axios lidam bem com isso. |
| Corpo | Só `Content-Length`. `Transfer-Encoding` → `501` | O axios no browser sempre manda `Content-Length` para JSON. |
| Envelope JSON | Igual ao back: `{status, result, error}` | O front já trata esse formato (`api_response.ts` do Adonis). |
| Nomes das chaves | camelCase, igual à `interface Animal` do front (`src/app/adote/[id]/page.tsx`) | O front reaproveita os cards. |
| Id do pet | `uuid` (string) | Os ids numéricos têm `serializeAs: null` no back. |
| Bind | `127.0.0.1:8080` por padrão | Next=3000, Adonis=3333. Localhost reduz a superfície de ataque. |
| CORS | Allowlist que ecoa o `Origin` exato, **sem** credentials. O front usa uma instância axios separada com `withCredentials: false` | A instância atual do front tem `withCredentials: true`, e com credentials o `*` é proibido. |
| Status `Adotado` | Descartado no carregamento (é contado, não é erro). `Pendente` aparece em `/pets`, mas o ML o exclui do `/match` (filtro rígido `status == Disponivel`, PLANO-ML §3) | O back só exclui `Adotado` da listagem. |
| Idade | `idadeAnos` (número) calculado **na geração do snapshot** pela regra do PLANO-ML §1c: `(hoje − dataNascimento)/365.25`, com fallback no texto `idade` | Determinístico e testável. O C++ não lida com datas. |
| Strings → ML | O servidor normaliza `especie`/`raca`/`cor` (minúsculas, sem acento, aparadas) tanto no catálogo quanto no sonho. Na resposta, os nomes originais são mantidos | PLANO-ML §1c |

---

## 1. Arquitetura e módulos

### 1.1 Layout de arquivos

```
bicho-capiba-match/
  CMakeLists.txt
  data/catalog.json                 # snapshot (5 pets do seed, à mão)
  scripts/export-catalog.mjs        # gera o snapshot a partir do back (Node 18+, fetch nativo)
  scripts/smoke.sh                  # curls de demonstração
  models/match_model.txt            # gerado pelo match_train (PLANO-ML §6). Opcional (pasta da ML)
  src/ml/                           # libmatch_ml (PLANO-ML.md). Obrigatória (o stub foi removido, ver Desvios 6)
  src/server/
    net/Fd.hpp                      # RAII do file descriptor
    net/Socket.hpp/.cpp             # TcpListener, recv/send com EINTR, timeouts, SIGPIPE
    net/ThreadPool.hpp/.cpp         # fila limitada de Fd + workers
    net/SignalPipe.hpp/.cpp         # self-pipe para SIGINT/SIGTERM
    http/Status.hpp                 # código → frase ("Not Found")
    http/Request.hpp                # struct Request
    http/Response.hpp/.cpp          # builder + serialize()
    http/Parser.hpp/.cpp            # parse_head() puro + read_request() sobre socket
    http/Router.hpp/.cpp            # método+caminho, :params, 404/405, Allow
    http/Middleware.hpp/.cpp        # logging, cors, errors (cadeia)
    http/HttpError.hpp              # exceção com status + code + message + details
    http/Connection.hpp/.cpp        # lê → pipeline → escreve → fecha
    json/Json.hpp/.cpp              # Value, parse, dump, ParseError
    app/Config.hpp/.cpp             # args + env + validação
    app/Catalog.hpp/.cpp            # PetRecord, load_catalog(), CatalogStore (shared_mutex)
    app/Validation.hpp/.cpp         # valida o perfil dos sonhos (coleta todos os erros)
    app/Normalize.hpp/.cpp          # minúsculas + remoção de acento (tabela UTF-8 Latin-1) + trim
    app/MlAdapter.hpp/.cpp          # PetRecord/JSON ↔ match::Pet / MatchQuery / MatchResult
    app/Handlers.hpp/.cpp           # endpoints
    app/Logger.hpp/.cpp             # log com mutex, stderr
    main.cpp
  tests/
    harness/Test.hpp, harness/main.cpp   # ver §5.1 (unificar com tests/ml/mini_test.hpp)
    unit/test_json.cpp, test_parser.cpp, test_router.cpp, test_validation.cpp, test_catalog.cpp, test_cors.cpp
    integration/test_server.cpp     # sobe o binário (fork/exec) e fala por socket cru
    integration/test_fuzz.cpp
    integration/test_load.cpp
    fixtures/catalog_5.json, catalog_invalid.json, catalog_with_adotado.json
```

Namespaces: `bc::net`, `bc::http`, `bc::json`, `bc::app`. A ML usa `namespace match` (PLANO-ML §6).

### 1.2 Camada de socket

| Peça | Especificação |
|---|---|
| `Fd` | Só pode ser movido (`Fd(Fd&&) noexcept`; cópia `= delete`). Tem `int get() const`, `int release()`, `void reset(int = -1)`, `explicit operator bool`. O destrutor faz `::close` se `fd >= 0`. Não repete `close` em `EINTR`. |
| `TcpListener::bind(host, port, backlog=128)` | `socket(AF_INET, SOCK_STREAM)`, `SO_REUSEADDR`, `inet_pton` (só IPv4 literal: `127.0.0.1` ou `0.0.0.0`), `bind`, `listen`. `port()` lê a porta real via `getsockname` (necessário com `--port 0` nos testes). Em erro lança `std::system_error(errno)`. |
| `accept()` | Repete em `EINTR`. Em `ECONNABORTED`/`EMFILE` faz log e continua. Aplica `SO_RCVTIMEO`/`SO_SNDTIMEO` no fd aceito. No macOS (`#ifdef SO_NOSIGPIPE`) aplica também `SO_NOSIGPIPE`. |
| `recv_some(fd, buf, n)` | Repete em `EINTR`. `EAGAIN`/`EWOULDBLOCK` significa timeout de leitura (vira `408`). `0` significa que o cliente fechou. |
| `send_all(fd, data)` | Laço até enviar tudo (envio parcial). Usa a flag `MSG_NOSIGNAL` se definida (Linux), senão 0. `EPIPE`/`ECONNRESET` → desiste em silêncio (log em debug). |
| SIGPIPE | `std::signal(SIGPIPE, SIG_IGN)` global em `main`, mais `SO_NOSIGPIPE`/`MSG_NOSIGNAL` como reforço. |

### 1.3 Concorrência

| Opção | Prós | Contras | Veredito |
|---|---|---|---|
| Thread por conexão | Trivial | Sem limite: 1000 conexões viram 1000 threads (DoS fácil) | Não |
| Loop único com `poll`/`kqueue` | Escala | Parser incremental com estado por conexão; kqueue≠epoll, então nada portátil; difícil de explicar | Não |
| **Pool fixo + fila limitada** | Limite claro (threads + fila), código simples e bloqueante, ótimo para a aula | Conexões lentas ocupam worker (mitigado por timeouts) | **Sim** |

- `ThreadPool(size_t threads, size_t queue_cap, std::function<void(Fd)> work)`.
- `bool try_submit(Fd&&)`: retorna `false` se a fila estiver cheia ou o pool estiver parando.
- `shutdown()`: liga `stopping_`, faz `notify_all`, os workers **esvaziam a fila** e então saem, e por fim `join`. O destrutor chama `shutdown()`.
- Thread principal = acceptor. Se `try_submit` falhar, o acceptor escreve na hora uma resposta `503` pronta (string constante, sem parse) e fecha o fd.
- Workers: `max(2, hardware_concurrency())`, limitado a 64. Fila: 64.
- Toda exceção que escapar do worker é capturada no topo do laço (log), para a thread nunca morrer.

### 1.4 Parser HTTP/1.1

Dividido em duas partes para ser testável:

1. `ReadResult read_request(int fd, const Limits&)`: lê do socket até achar `\r\n\r\n` (checando o limite do cabeçalho a cada `recv`). Chama `parse_head`, depois lê o restante do corpo até `Content-Length`, respeitando o prazo total.
2. `HeadResult parse_head(std::string_view head, const Limits&)`: **função pura**, sem I/O. Recebe o texto até o `\r\n\r\n` (exclusive).

| Regra | Limite/Comportamento | Erro |
|---|---|---|
| Tamanho da linha de requisição | ≤ 8 KiB | `414` `URI_TOO_LONG` |
| Cabeçalho total (linha + headers) | ≤ 16 KiB | `431` `HEADERS_TOO_LARGE` |
| Número de headers | ≤ 64 | `431` |
| Terminador de linha | Só `CRLF`. `\n` solto ou `\r` solto dentro do cabeçalho | `400` |
| Linha de requisição | Exatamente `METHOD SP TARGET SP VERSION` (um espaço só) | `400` |
| Método | `[A-Z]{1,16}` | `400` |
| Versão | `HTTP/1.1` ou `HTTP/1.0`. Outro `HTTP/x.y` → `505`. Qualquer outra coisa → `400` | `505`/`400` |
| Target | origin-form: começa com `/`, bytes `0x21–0x7E`, sem `#`. absolute-form e `*` | `400` |
| Path/query | Divide no primeiro `?`. A query vira `map<string,string>` com percent-decoding e `+`→espaço (`%` inválido → `400`). O path **não** é decodificado. Uma barra final é removida (exceto em `/`) | `400` |
| Header | `nome: valor`. O nome é token (`[!#$%&'*+.^_`|~0-9A-Za-z-]`) sem espaço antes do `:`. O valor é aparado (SP/HT). Linha que começa com SP/HT (obs-fold) é rejeitada. Byte `0x00` em qualquer lugar é rejeitado | `400` |
| Nomes | Guardados em minúsculas. Duplicados são unidos com `", "`, exceto `content-length` (valores diferentes → `400`) e `host` (duplicado → `400`) | `400` |
| `Host` | Obrigatório em HTTP/1.1 | `400` |
| `Content-Length` | Só dígitos, sem sinal, ≤ `max_body` (64 KiB). Ausente = corpo vazio (RFC 9112). O tamanho é verificado **antes** de ler o corpo | `400`/`413` |
| `Transfer-Encoding` | Presente (qualquer valor) | `501` |
| `Expect: 100-continue` | Com CL válido, envia `HTTP/1.1 100 Continue\r\n\r\n` antes de ler o corpo (o curl manda esse header para corpos > 1 KiB). Outro valor de Expect | `417` |
| Bytes após o corpo | Ignorados (não há pipelining, conexão fecha) | — |
| Leitura | `SO_RCVTIMEO` = 5 s por `recv`, e prazo total de 10 s (`steady_clock`) checado entre os `recv` (contra slowloris) | `408` |
| Cliente fechou antes de terminar | Fecha sem responder | — |

```cpp
struct Request {
  std::string method, target, path, version;           // path sem query
  std::map<std::string, std::string> query;             // decodificada
  std::map<std::string, std::string> headers;           // nomes minúsculos
  std::map<std::string, std::string> params;            // preenchido pelo Router
  std::string body;
  std::string peer;                                     // "127.0.0.1:53122" (log)
  std::optional<std::string> header(std::string_view lower_name) const;
};
struct Limits { size_t max_request_line=8192, max_head=16384, max_headers=64,
                max_body=65536; int recv_timeout_ms=5000, total_timeout_ms=10000; };
```

### 1.5 Response

```cpp
class Response {
 public:
  static Response json(int status, const json::Value& body);
  static Response no_content(int status = 204);
  Response& header(std::string name, std::string value);   // substitui se já existir (case-insensitive)
  std::string serialize() const;
  int status; std::vector<std::pair<std::string,std::string>> headers; std::string body;
};
```
`serialize()` gera `HTTP/1.1 <code> <frase>\r\n`, depois os headers, sempre `Content-Length`, `Connection: close` e `Server: bicho-capiba-match/1.0`, e `Content-Type: application/json; charset=utf-8` quando há corpo. Termina com `\r\n` e o corpo. Não envia `Date` (opcional, fora do escopo).

### 1.6 Router

| Item | Regra |
|---|---|
| Registro | `add(method, pattern, Handler)` com `pattern` tipo `/pets/:id` |
| Match | Divide em segmentos por `/`. Os segmentos precisam ter a mesma quantidade. Segmento `:nome` captura qualquer segmento não vazio. Rotas literais têm prioridade sobre param (testa as literais primeiro) |
| 404 | Nenhum padrão casa o path → `404 NOT_FOUND` |
| 405 | O path casa mas o método não → `405 METHOD_NOT_ALLOWED` com header `Allow: GET, OPTIONS` (métodos registrados + `OPTIONS`) |
| `allowed_methods(path)` | Exposto para o preflight CORS |
| Tipos | `using Handler = std::function<Response(Request&)>;` |

### 1.7 Middlewares (cadeia)

`using Middleware = std::function<Response(Request&, const Handler& next)>;`. A cadeia é composta em `main`, de fora para dentro:

| Ordem | Middleware | Faz |
|---|---|---|
| 1 | `logging` | Mede o tempo e escreve uma linha em stderr: `2026-11-25T12:00:00Z 127.0.0.1:53122 POST /match 200 3.2ms 1834B`. O `Logger` usa mutex |
| 2 | `cors` | Fica **por fora** de `errors`, então as respostas de erro também levam os headers CORS (senão o axios não consegue ler `error.response.data`) |
| 3 | `errors` | `try { return next(req); }`: `HttpError` → status/code dele. `json::ParseError` → `400 INVALID_JSON` com `linha`/`coluna`. `std::exception` → `500 INTERNAL_ERROR` (só a mensagem genérica vai ao cliente, o detalhe vai ao log). `catch(...)` → `500` |
| 4 | `router` | Despacha |

Erros do parser (400/413/431/408...) acontecem antes da cadeia. O `Connection` monta a resposta de erro e, se os headers já foram parseados, aplica `cors::decorate(origin, resp)`.

**CORS**

| Situação | Resposta |
|---|---|
| Origem permitida | `Origin` exato em `MATCH_CORS_ORIGINS` (padrão `https://bichocapiba.trackr.fm`) **ou** `http://localhost[:porta]` / `http://127.0.0.1[:porta]` (checagem manual, sem `std::regex`) |
| Requisição normal, origem permitida | `Access-Control-Allow-Origin: <origin>` + `Vary: Origin`. Sem `Allow-Credentials` |
| Requisição normal, origem não permitida ou sem `Origin` | Processa normalmente, sem headers CORS (como o `cors()` do express: o browser bloqueia a leitura) |
| `OPTIONS` + `Access-Control-Request-Method` (preflight), path existente, origem permitida | `204` + `Allow-Origin`, `Vary: Origin`, `Access-Control-Allow-Methods: <allowed_methods(path)>`, `Access-Control-Allow-Headers: Content-Type, X-Admin-Token`, `Access-Control-Max-Age: 600` |
| Preflight com origem não permitida | `403 FORBIDDEN_ORIGIN` |
| `OPTIONS` em path inexistente | `404` |
| `OPTIONS` sem `Access-Control-Request-Method` | `204` + `Allow: ...` |

O preflight é resolvido **dentro** do middleware `cors`, sem chegar ao router.

### 1.8 JSON do zero

```cpp
namespace bc::json {
struct Value; struct Member;
using Array  = std::vector<Value>;
using Object = std::vector<Member>;               // preserva ordem (saída determinística)
struct Value {
  std::variant<std::nullptr_t, bool, double, std::string, Array, Object> v;
  // helpers: is_null/is_bool/is_number/is_string/is_array/is_object,
  // as_bool()/as_number()/as_string()/as_array()/as_object() (lançam TypeError),
  // const Value* find(std::string_view key) const;  // busca linear
  // Value& set(std::string key, Value v);           // builder p/ objetos
};
struct Member { std::string key; Value value; };   // definido depois de Value (vector aceita tipo incompleto em C++17)
struct ParseError : std::runtime_error { size_t offset, line, column; };  // linha/coluna começam em 1
struct ParseOptions { size_t max_depth = 64; };
Value parse(std::string_view text, const ParseOptions& = {});
std::string dump(const Value&, int indent = -1);   // -1 = compacto
}
```

| Regra | Decisão |
|---|---|
| Gramática | RFC 8259 estrita. Whitespace = SP/HT/LF/CR. Lixo depois do valor raiz → erro |
| Números | Valida a gramática à mão (`-?(0|[1-9]\d*)(\.\d+)?([eE][+-]?\d+)?`) e só então converte com `std::strtod` numa cópia da fatia. O programa nunca chama `setlocale`, então o locale é "C". `±inf` (overflow) → erro. Sem `NaN`/`Infinity`, zero à esquerda, `+1`, `.5`, `1.` |
| Strings | Escapes `\" \\ \/ \b \f \n \r \t \uXXXX`. `\u` vira UTF-8, com pares surrogate. Surrogate solto → erro. Byte de controle < 0x20 cru → erro. Bytes ≥ 0x80 passam sem validação |
| Objetos | Chave duplicada → erro (`"chave duplicada 'a'"`). Vírgula final → erro |
| Profundidade | > `max_depth` → erro |
| Erro | `ParseError` com mensagem em PT, `offset` em bytes, `line`/`column` |
| `dump` números | Inteiro exato com \|v\| < 2^53 sai sem ponto (`3`). Senão tenta `%.15g`, reparseia, e se não for igual usa `%.17g` (mais curto que faz round-trip). `-0` → `0`. NaN/inf → `null` |
| `dump` strings | Escapa `"`, `\\`, `\b\f\n\r\t`, e outros < 0x20 como `\u00XX`. `/` e UTF-8 saem crus |

### 1.9 Config

Precedência: **argumento > variável de ambiente > padrão**. Tudo é validado (função pura) **antes** de abrir arquivo ou socket. Inválido → mensagem + `exit(2)`.

| Arg | Env | Padrão | Validação |
|---|---|---|---|
| `--host` | `MATCH_HOST` | `127.0.0.1` | IPv4 literal |
| `--port` | `MATCH_PORT` | `8080` | inteiro 0–65535 (0 = porta livre, para testes) |
| `--catalog` | `MATCH_CATALOG` | `data/catalog.json` | não vazio |
| `--model` | `MATCH_MODEL` | `models/match_model.txt` | se o arquivo não existir → aviso no log e `Matcher()` padrão (`treinado=false`). Se existir e `Matcher::load` falhar → `exit(1)` |
| `--threads` | `MATCH_THREADS` | `max(2, hw)` | 1–64 |
| `--queue` | `MATCH_QUEUE` | `64` | 1–4096 |
| — | `MATCH_CORS_ORIGINS` | `https://bichocapiba.trackr.fm` | lista separada por vírgula, cada item `http(s)://...` sem barra final |
| — | `MATCH_ADMIN_TOKEN` | vazio (desligado) | se definido, ≥ 8 chars |
| `--max-body` | — | `65536` | 1 KiB–1 MiB |

Ordem do startup: config (puro) → validar → carregar catálogo (I/O) → carregar o modelo (`match::Matcher::load`, uma vez só, nunca recarregado em runtime) → `SIGPIPE` ignorado + handlers de sinal → `bind`/`listen` → imprime **na stdout** `ouvindo em http://127.0.0.1:<porta>` (primeira linha, usada pelos testes) → inicia o pool → laço de accept. Se o catálogo inicial falhar: log + `exit(1)` (falha rápido).

### 1.10 Encerramento gracioso

| Passo | Detalhe |
|---|---|
| Sinal | `sigaction(SIGINT/SIGTERM)` → o handler só faz `write(pipe_w, "x", 1)` (async-signal-safe). Pipe criado com `pipe()` + `O_NONBLOCK` + `FD_CLOEXEC` via `fcntl` |
| Accept | `poll({listen_fd, pipe_r}, -1)`. Se `pipe_r` está legível → sai do laço. `EINTR` em `poll` → continua |
| Dreno | Fecha o listener e chama `pool.shutdown()`: os workers terminam a conexão atual e as que já estão na fila. O tempo é limitado pelos timeouts (≤ 10 s) |
| Saída | Log `encerrado` e `return 0` |

---

## 2. Endpoints e contrato JSON

### 2.1 Envelope

```json
// sucesso
{ "status": "OK", "result": { ... }, "error": null }
// erro
{ "status": 422, "result": null,
  "error": { "code": "VALIDATION_ERROR", "message": "Perfil inválido",
             "details": [ { "campo": "sonho.portes[0]", "problema": "valor deve ser um de: Pequeno, Medio, Grande" } ] } }
```
`details` só aparece em `VALIDATION_ERROR`/`CATALOG_INVALID`. Em `INVALID_JSON`, `error` traz `"linha"` e `"coluna"`.

### 2.2 Objeto `Pet` (usado em `/pets`, `/pets/:id` e `/match`)

```json
{ "id": "6f1c...uuid", "nome": "Rex", "especie": "Cachorro", "raca": "SRD", "cor": "Caramelo",
  "sexo": "M", "porte": "Medio", "idadeAnos": 4.0, "castrado": true,
  "sociavelAnimal": true, "sociavelPessoa": null, "necessidadesEspeciais": null,
  "statusAnimal": "Disponivel", "images": ["https://.../rex1.jpg"], "vacinas": ["V10", "Antirrábica"],
  "ong": { "nome": "ONG X", "bairro": "Aflitos", "cidade": "Recife", "latitude": -8.04, "longitude": -34.9 } }
```
Conversão para `match::Pet` (no `MlAdapter`, feita uma vez no load): `especie`/`raca`/`cor` normalizados (`raca`/`cor` null → `""`); `porte`/`sexo`/`statusAnimal` → enums; `necessidadesEspeciais` → `true` se não for nulo nem vazio depois do trim; `numVacinas = vacinas.size()`; `lat`/`lon` = `ong.latitude`/`ong.longitude`.

### 2.3 Formato do snapshot `data/catalog.json`

```json
{ "version": 1, "generatedAt": "2026-11-25T12:00:00Z", "source": "seed|api",
  "pets": [ <Pet>, ... ] }
```

Validação do arquivo, **tudo em memória e antes da troca**:

| # | Regra (ordem barata → cara) | Falha |
|---|---|---|
| 1 | `stat`: arquivo existe e tem ≤ 16 MiB (antes de ler) | `500 CATALOG_IO` / `422 CATALOG_INVALID` |
| 2 | JSON válido. O `load_catalog` captura o `json::ParseError` **ele mesmo** e o converte, então o erro nunca chega ao middleware como `400 INVALID_JSON` | `422 CATALOG_INVALID` (com linha/coluna) |
| 3 | `version == 1`, `pets` é array com ≤ 10 000 itens | `422` |
| 4 | Para **todos** os itens (1ª passada, só coleta erros, até 20): `id` string 1–64 único; `nome` 1–100; `especie` 1–50; `raca`/`cor` string ≤50 ou null; `sexo` ∈ {M,F}; `porte` ∈ {Pequeno,Medio,Grande} (**obrigatório**, porque `match::Pet::porte` não é optional; o exportador descarta pets sem porte e avisa); `idadeAnos` número 0–40 ou null; `castrado`/`sociavel*` bool ou null; `necessidadesEspeciais` string ≤200 ou null; `statusAnimal` ∈ {Disponivel,Adotado,Pendente}; `images` array ≤10 de strings `http(s)://` ≤2048; `vacinas` array ≤50 de strings ou ausente (= `[]`); `ong` objeto ou null, com `latitude` em [−90,90] e `longitude` em [−180,180] ou null; chaves desconhecidas são ignoradas | `422` com `details: [{campo:"pets[3].porte",...}]` |
| 5 | Só depois: constrói `Catalog` (descarta `Adotado`, monta o índice id→posição, o conjunto de espécies normalizadas e o `std::vector<match::Pet>` paralelo a `pets`) | — |
| 6 | Troca atômica do ponteiro | — |

### 2.4 Tabela de endpoints

| Método e path | Request | 200 `result` | Erros |
|---|---|---|---|
| `GET /health` | — | `{ "ok": true, "uptimeSegundos": 12, "pets": 5, "catalogoCarregadoEm": "2026-11-25T12:00:00Z", "catalogoGeradoEm": "...", "modeloTreinado": true }` | — |
| `GET /pets?especie=Gato&limite=20&offset=0` | query: `especie` opcional (compara as versões normalizadas dos dois lados: `gato` = `Gato`), `limite` inteiro 1–100 (padrão 20), `offset` inteiro ≥0 (padrão 0) | `{ "pets": [Pet...], "total": 5, "limite": 20, "offset": 0 }` (`total` = após o filtro) | `422` query inválida |
| `GET /pets/:id` | — | `Pet` | `404 PET_NOT_FOUND` |
| `POST /match` | ver 2.5 | ver 2.5 | `400 INVALID_JSON`, `413`, `415`, `422`, `503 CATALOG_EMPTY` |
| `POST /catalog/reload` | corpo ignorado. Header `X-Admin-Token` se `MATCH_ADMIN_TOKEN` estiver definido | `{ "pets": 5, "ignorados": 1, "carregadoEm": "...", "geradoEm": "..." }` | `401 UNAUTHORIZED`, `409 RELOAD_IN_PROGRESS`, `422 CATALOG_INVALID` (mantém o antigo), `500 CATALOG_IO` |
| `GET /model` | — | De `Matcher::model()`: `{ "versao": 1, "treinado": true, "alpha": 0.7, "k": 20, "bias": -0.1234, "features": [ {"campo":"especie","theta":-2.1,"peso":2.1}, ... ] (15 itens, ordem do enum), "metricas": { "auc_teste": 0.91, ... } }` | — |
| qualquer `OPTIONS` | preflight | `204` (§1.7) | `403`, `404` |

O path do catálogo **nunca** vem do cliente: só do arg/env no startup. O servidor não serve arquivos. Por isso não existe superfície de path traversal.

### 2.5 `POST /match`

**Request** (`Content-Type: application/json`). Espelha `match::MatchQuery` = `sonho` (DreamProfile) + `contexto` (UserContext). Campo ausente ou `null` = "tanto faz":
```json
{ "sonho": {
    "especies": ["Cachorro"],       // array ≤10 de strings 1–50 (vazio = tanto faz)
    "especieObrigatoria": false,    // bool, padrão false (true = filtro rígido)
    "racas": [], "cores": [],       // arrays ≤20 de strings 1–50
    "portes": ["Medio", "Grande"],  // subconjunto de {Pequeno, Medio, Grande}, sem repetição
    "sexo": null,                   // "M" | "F" | null
    "idadeMin": 1, "idadeMax": 5,   // número 0–40 | null; min ≤ max quando os dois existem
    "castrado": "Quero",            // "TantoFaz" | "Quero" | "NaoQuero", padrão "TantoFaz"
    "querVacinado": false,          // bool, padrão false
    "aceitaNecessidadesEspeciais": true,  // bool, padrão true
    "raioKm": null                  // número 0–20000 | null; exige contexto.lat/lon
  },
  "contexto": {                     // opcional inteiro; o front preenche com o perfil do usuário logado (model User do back)
    "possuiCriancas": true, "possuiAnimais": false, "areaExterna": false, "experienciaComAnimais": null,  // bool | null
    "tipoResidencia": "apartamento",   // string | null → casa/apartamento/sitio/chacara mapeados; outros valores → nullopt (PLANO-ML §1c)
    "tempoDisponivel": "poucas-horas", // string | null → fins-de-semana/poucas-horas/meio-periodo/periodo-integral; outros → nullopt
    "lat": -8.05, "lon": -34.9      // número | null; lat em [−90,90], lon em [−180,180]; os dois juntos ou nenhum
  },
  "limite": 10                      // inteiro 1–50, padrão 10
}
```
As strings de `especies`/`racas`/`cores` são normalizadas antes de chegar ao ML (por exemplo, `"Cachorro"` vira `"cachorro"`). `MatchConfig{ k = model().k, limite, alpha = model().alpha }`.

**Ordem de validação (barato primeiro, tudo antes do ML):**

| Passo | Checagem | Erro |
|---|---|---|
| 1 | (socket) `Content-Length` ≤ 64 KiB, conferido antes de ler o corpo | `413 PAYLOAD_TOO_LARGE` |
| 2 | Rota/método | `404`/`405` |
| 3 | `Content-Type` começa com `application/json` (sem diferenciar maiúsculas) | `415 UNSUPPORTED_MEDIA_TYPE` |
| 4 | `json::parse` (profundidade ≤ 64) | `400 INVALID_JSON` |
| 5 | Validação de esquema **completa**, coletando **todos** os erros: a raiz é objeto e só tem as chaves `sonho`, `contexto` e `limite`; `sonho` é obrigatório e é objeto; só chaves conhecidas em `sonho`/`contexto` (pega erro de digitação como `"porte"` no lugar de `"portes"`); tipos/enums/faixas acima (enum exato, case-sensitive). Inclui **todas** as regras que o `Matcher::rank` checa (PLANO-ML §6): `idadeMin ≤ idadeMax`, `raioKm ≥ 0`, lat/lon na faixa, `raioKm` sem lat/lon → erro. `limite` inteiro (`v == floor(v)`) entre 1 e 50. "Tudo tanto faz" **é permitido** (o ML devolve D=0 para todos e ordena por petId) | `422 VALIDATION_ERROR` |
| 6 | Pega o snapshot (`shared_ptr` copiado sob `shared_lock`). Se tiver 0 pets → erro. Se `especieObrigatoria == true`, cada item de `especies` precisa existir no conjunto **do catálogo carregado** (o `details` lista as permitidas). Sem isso, a resposta seria uma lista vazia silenciosa | `503 CATALOG_EMPTY` / `422` |
| 7 | `matcher.rank(catalog.ml_pets, query, cfg)` (const, sem lock). Se lançar `std::invalid_argument`, é bug do validador: vira `422` + log de aviso. Outra exceção vira `500` | `422`/`500` |

**Response 200:**
```json
{ "status": "OK", "error": null, "result": {
  "avaliados": 5, "modeloTreinado": true, "catalogoGeradoEm": "2026-11-25T12:00:00Z",
  "resultados": [
    { "pet": <Pet>, "score": 92, "scoreExato": 0.9213, "probRL": 0.95, "similaridade": 0.8533,
      "distanciaGower": 0.1467, "pesoComparado": 7.5,
      "detalhes": [ { "campo": "porte", "distanciaParcial": 0.5, "peso": 2.0, "contribuicao": -0.61 },
                    { "campo": "idade", "distanciaParcial": 0.0667, "peso": 1.5, "contribuicao": -0.05 } ] } ] } }
```
- Mapeamento direto de `match::MatchResult`. `score` é o **inteiro** 0–100 do ML. Os outros números são arredondados a 4 casas no adapter. `probRL = -1` quando o modelo não foi treinado (repassado como está).
- `detalhes` traz só as features com `parciais.delta[f] == true`: `distanciaParcial = parciais.d[f]`, `peso = model().pesos[f]`, `contribuicao = contribuicao[f]`. Os nomes do enum viram camelCase: `especie, raca, cor, porte, sexo, idade, castrado, vacinas, necessidadesEspeciais, distancia, criancas, outrosAnimais, espaco, tempo, experiencia`.
- A ordem é a do ML (`scoreExato` desc, `petId` asc). O servidor não reordena. No máximo `limite` itens. `avaliados` = número de pets do catálogo passados ao ML. Uma lista vazia é uma resposta 200 válida.
- `pet` é obtido por `by_id[petId]` (o `id` do resultado sempre existe no snapshot usado).

### 2.6 Códigos de erro

| HTTP | `code` | Quando |
|---|---|---|
| 400 | `BAD_REQUEST` | HTTP malformado (§1.4) |
| 400 | `INVALID_JSON` | parse falhou (`linha`, `coluna`) |
| 401 | `UNAUTHORIZED` | token admin ausente ou errado (comparação em tempo constante) |
| 403 | `FORBIDDEN_ORIGIN` | preflight de origem fora da allowlist |
| 404 | `NOT_FOUND` / `PET_NOT_FOUND` | rota / pet |
| 405 | `METHOD_NOT_ALLOWED` | com header `Allow` |
| 408 | `REQUEST_TIMEOUT` | prazo de leitura estourado |
| 409 | `RELOAD_IN_PROGRESS` | `try_lock` do mutex de reload falhou |
| 413 | `PAYLOAD_TOO_LARGE` | CL > `max_body` |
| 414 | `URI_TOO_LONG` | linha de requisição > 8 KiB |
| 415 | `UNSUPPORTED_MEDIA_TYPE` | `POST /match` sem `application/json` (só nessa rota. O `/catalog/reload` ignora o corpo e o Content-Type) |
| 417 | `EXPECTATION_FAILED` | `Expect` ≠ `100-continue` |
| 422 | `VALIDATION_ERROR` / `CATALOG_INVALID` | esquema |
| 431 | `HEADERS_TOO_LARGE` | cabeçalho grande demais / headers demais |
| 500 | `INTERNAL_ERROR` / `CATALOG_IO` | exceção / não leu o arquivo |
| 501 | `NOT_IMPLEMENTED` | `Transfer-Encoding` |
| 503 | `SERVER_BUSY` / `CATALOG_EMPTY` | fila cheia / sem pets |
| 505 | `HTTP_VERSION_NOT_SUPPORTED` | versão ≠ 1.0/1.1 |

### 2.7 Exportador `scripts/export-catalog.mjs` (Node 18+, sem dependências)

Uso: `node scripts/export-catalog.mjs --api http://localhost:3333 --out data/catalog.json`. Escreve primeiro num arquivo temporário e depois faz `rename`, assim o servidor nunca lê um arquivo pela metade.

| Campo do snapshot | Origem no back |
|---|---|
| lista de uuids | `GET /api/animals?page=N&limit=100` até `pagination.lastPage` (`result[].uuid`) |
| demais campos | `GET /api/animals/:uuid` → `result` |
| `id` | `uuid` |
| `especie`, `raca`, `cor` | `.nome` do objeto (ou a string, como o `nameOf` do front) |
| `idadeAnos` | regra do PLANO-ML §1c (`dataNascimento`/`data_nascimento` → `(agora − data)/365.25`, 1 casa; fallback no texto `idade`) |
| `castrado`, `sociavelAnimal`, `sociavelPessoa` | aceita `sociavel_animal` ou `sociavelAnimal`; `0/1` → bool (como o `toFlag` do front); null fica null |
| `images` | `fotos[].url` |
| `vacinas` | **`[]`**: o `show` não faz preload de `vacinas` (ver perguntas em aberto) |
| `ong` | `nome`, `bairro`, `cidade`; `latitude`/`longitude` são string no back → `Number()`, e se não for finito vira `null` |
| pets sem `porte` | descartados, com aviso no stderr |

---

## 3. Robustez e segurança

| Risco | Mitigação |
|---|---|
| Cabeçalho/corpo gigantes | 8 KiB por linha, 16 KiB de cabeçalho, 64 headers, 64 KiB de corpo. O limite é checado **antes** de alocar ou ler |
| Slowloris / cliente parado | `SO_RCVTIMEO` 5 s + prazo total 10 s → `408`. `SO_SNDTIMEO` 5 s na escrita |
| Leituras/escritas parciais | Laços `recv_some`/`send_all` com buffer acumulado. Testado com `socketpair` byte a byte |
| SIGPIPE (cliente fecha no meio) | `SIG_IGN` + `SO_NOSIGPIPE` (macOS) / `MSG_NOSIGNAL` (Linux) |
| `EINTR` | Repetir em `accept`/`recv`/`send`/`poll` |
| Excesso de conexões | Pool + fila limitada → `503` imediato vindo do acceptor |
| Exceção em handler | Middleware `errors`. O laço do worker também tem um `catch(...)` |
| Reload concorrente com `/match` | `CatalogStore` (abaixo). Leitores nunca seguram lock durante o ML |
| Reload parcial | Valida tudo, constrói um catálogo novo e só então troca. Se falhar, o antigo continua |
| Path traversal | O path do catálogo só vem da config. Nenhum endpoint lê arquivo a partir de input |
| Recursão JSON (stack overflow) | `max_depth` 64 |
| JSON numérico estranho | Gramática estrita + overflow → erro. NaN nunca sai do `dump` |
| Token admin | Comparação em tempo constante. O token nunca vai para o log |
| Exposição | Bind em `127.0.0.1` por padrão |

```cpp
class CatalogStore {
 public:
  std::shared_ptr<const Catalog> snapshot() const { std::shared_lock lk(m_); return cur_; }
  void replace(std::shared_ptr<const Catalog> c) { std::unique_lock lk(m_); cur_ = std::move(c); }
  std::mutex& reload_mutex() { return reload_m_; }   // POST /catalog/reload usa try_lock
 private:
  mutable std::shared_mutex m_;   // std::atomic<shared_ptr> só existe em C++20
  std::shared_ptr<const Catalog> cur_;
  std::mutex reload_m_;
};
struct Catalog {                  // imutável depois de construído
  std::vector<PetRecord> pets; std::unordered_map<std::string, size_t> by_id;
  std::set<std::string> especies;            // normalizadas
  std::vector<match::Pet> ml_pets;           // mesma ordem de `pets`
  std::string generated_at, loaded_at; size_t skipped;
};
```

---

## 4. Build (CMake, C++17)

```cmake
cmake_minimum_required(VERSION 3.20)
project(bicho_capiba_match LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17) ; set(CMAKE_CXX_STANDARD_REQUIRED ON) ; set(CMAKE_CXX_EXTENSIONS OFF)
option(BC_SANITIZE   "ASan + UBSan"            OFF)
option(BC_TSAN       "ThreadSanitizer"         OFF)   # não junto com BC_SANITIZE (FATAL_ERROR)
option(BC_WERROR     "Warnings viram erro"     OFF)
find_package(Threads REQUIRED)
# flags (interface lib bc_warnings): -Wall -Wextra -Wpedantic -Wshadow -Wnon-virtual-dtor [-Werror]
# sanitizers: -fsanitize=address,undefined -fno-omit-frame-pointer (compile + link) | -fsanitize=thread
if(NOT EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/src/ml/CMakeLists.txt)
  message(FATAL_ERROR "src/ml/CMakeLists.txt não encontrado: a libmatch_ml é obrigatória")
endif()
add_subdirectory(src/ml)          # define `match_ml` (libmatch_ml.a) com include PUBLIC `src` → "ml/matcher.hpp"
add_library(bc_server_core STATIC <todos os .cpp de src/server exceto main.cpp>)
target_link_libraries(bc_server_core PUBLIC match_ml Threads::Threads)
add_executable(match_server src/server/main.cpp)          ; target_link_libraries(match_server bc_server_core)
add_executable(server_unit_tests  tests/harness/main.cpp tests/unit/*.cpp)        # lista explícita, sem glob
add_executable(server_integration_tests tests/harness/main.cpp tests/integration/*.cpp)
enable_testing()
add_test(NAME unit COMMAND server_unit_tests)
add_test(NAME integration COMMAND server_integration_tests $<TARGET_FILE:match_server> ${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures)
```

Contrato com `src/ml` (PLANO-ML §6): target `match_ml`, `#include "ml/matcher.hpp"`, `namespace match`, só STL. O `src/ml/CMakeLists.txt` também traz `match_train` e `match_ml_tests` (com `add_test` próprio), e o `ctest` da raiz roda tudo. O `cmake_minimum_required` da raiz (3.20) vale para o projeto inteiro (o da ML pede ≥ 3.14).

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug -DBC_SANITIZE=ON && cmake --build build -j
ctest --test-dir build --output-on-failure
cmake -S . -B build-tsan -DBC_TSAN=ON && cmake --build build-tsan -j && ctest --test-dir build-tsan -R integration
./build/match_server --port 8080 --catalog data/catalog.json
```

---

## 5. Plano de testes

### 5.1 Harness próprio (`tests/harness/Test.hpp`, ~80 linhas)

Decisão: **um harness só para o projeto inteiro**. A ML planeja `tests/ml/mini_test.hpp` (CHECK, CHECK_NEAR, registro). O primeiro módulo a ser implementado cria `tests/common/mini_test.hpp` com a união das macros abaixo + `CHECK_NEAR`, e o outro reaproveita (ver perguntas em aberto).

| Macro | Comportamento |
|---|---|
| `TEST(nome)` | Registra a função num `std::vector` estático (struct registradora) |
| `CHECK(expr)` / `CHECK_EQ(a,b)` | Registra a falha com `arquivo:linha` (e os dois valores, via `operator<<`) e continua |
| `REQUIRE(expr)` | Falha e aborta o teste (lança `AbortTest`) |
| `CHECK_THROWS_AS(expr, Tipo)` | Espera a exceção |
| `main(argc, argv)` | Roda todos ou só os que contêm `argv[1]` no nome. Imprime `[OK]/[FALHOU]` e o resumo. Retorna ≠0 se houve falha. O teste de integração recebe o path do binário em `argv` |

### 5.2 Unitários — JSON

| Entrada | Esperado |
|---|---|
| `null`, `true`, `false` | tipos certos |
| `0`, `-0`, `12.5e3`, `-1.5E-2` | 0, 0, 12500, -0.015 |
| `"a\"b\\c\n"` | `a"b\c` + LF |
| `"é"` | bytes `C3 A9` |
| `"😀"` | bytes `F0 9F 98 80` |
| `[1,[2,[3]]]` | aninhado |
| `{"b":1,"a":[true,null]}` | ordem preservada (`b`, `a`) |
| `  {}  ` | objeto vazio |
| `""` (vazio) | erro offset 0 |
| `[1,2,]` | erro offset 5 |
| `{"a":1,}`, `{"a" 1}`, `{"a":1,"a":2}` | erro (o último: "chave duplicada") |
| `01`, `1.`, `.5`, `+1`, `1e`, `NaN`, `Infinity`, `1e400` | erro |
| `"abc`, `"\x"`, `"\ud83d"`, `"a<0x01>b"` | erro |
| 65 `[` aninhados | erro de profundidade; 64 → ok |
| `{} x` | erro (lixo no final) |
| `"{\n  \"a\": tru\n}"` | erro com `line=2`, `column=8` (o erro aponta o **início** do token inválido) |
| dump `3.0` / `0.1` / `1e21` / `-0.0` / NaN | `3` / `0.1` / `1e+21` / `0` / `null` |
| dump `"\x01\"\\/é"` | `"\u0001\"\\/é"` |
| Round-trip | para cada entrada válida acima: `parse(dump(parse(s))) == parse(s)` (operator== de Value) |

### 5.3 Unitários — Parser HTTP (`parse_head`)

| Caso | Esperado |
|---|---|
| `GET /health HTTP/1.1` + `Host: x` | método/path ok |
| `GET /pets?especie=Gato&limite=5&q=a%20b+c` | query `{especie:Gato, limite:5, q:"a b c"}` |
| `Content-Length` vs `content-length` | mesmo header |
| `Host:   localhost  ` | valor `localhost` |
| HTTP/1.1 sem Host / HTTP/1.0 sem Host | 400 / ok |
| `HTTP/2.0` / `HTTX/1.1` | 505 / 400 |
| `GET /health` (2 partes), espaço duplo, método `get` | 400 |
| Header sem `:`, `Host : x`, obs-fold, byte NUL, `\n` solto | 400 |
| CL `abc`, `-1`, dois CL diferentes, dois CL iguais | 400, 400, 400, ok |
| CL 70000 | 413 |
| `Transfer-Encoding: chunked` | 501 |
| 65 headers / cabeçalho 17 KiB / linha 9 KiB | 431 / 431 / 414 |
| Target `http://x/a`, `*`, `/a#b` | 400 |
| `/pets/` | path `/pets` |
| `%zz` na query | 400 |

`read_request` com `socketpair` + thread escritora: (a) bytes enviados 1 a 1 → requisição completa; (b) corpo dividido em 3 pedaços; (c) para no meio do cabeçalho com `total_timeout_ms=200` → 408; (d) fecha no meio → "cliente fechou"; (e) `Expect: 100-continue` → o leitor recebe `100 Continue` antes de mandar o corpo.

### 5.4 Unitários — Router, CORS, validação, catálogo

| Caso | Esperado |
|---|---|
| `GET /pets/abc` | params `id=abc` |
| `/a/b` literal vs `/a/:x` | literal ganha |
| `POST /health` | 405 + `Allow: GET, OPTIONS` |
| `GET /nada`, `GET /pets/a/b` | 404 |
| CORS `http://localhost:3000`, `http://127.0.0.1`, `https://bichocapiba.trackr.fm` | permitidas |
| CORS `http://localhost.evil.com`, `https://localhost:3000`, `http://localhost:abc` | negadas |
| `/match` `{}` | 422 `sonho` obrigatório |
| `{"sonho":{}}` | ok (tudo tanto faz) |
| `portes:["medio"]`, `portes:["Medio","Medio"]`, `idadeMin:-1`, `idadeMax:41`, `idadeMin:"3"`, `idadeMin:5,idadeMax:2`, `castrado:"sim"`, `raioKm:10` sem lat/lon, só `lat` sem `lon`, `lat:91`, `limite:0`, `51`, `2.5`, chave `porte` em `sonho`, chave extra na raiz | 422 cada |
| `tipoResidencia:"outros"`, `tempoDisponivel:"xyz"` | ok → `nullopt` (regra do ML) |
| 3 erros juntos | `details` com 3 itens |
| `sonho:[]`, `especies:"Gato"` (não array) | 422 |
| `especies:["Dragao"], especieObrigatoria:true` com o catálogo de fixture | 422 listando as espécies |
| `especies:["Dragao"]` sem obrigatória | 200 (o campo só pontua) |
| Normalização: `"Cão Médio"`, `"  GATO "`, `"Ação"` | `"cao medio"`, `"gato"`, `"acao"` |
| Adapter: `MatchResult` com `delta` = {PORTE, IDADE} | `detalhes` com 2 itens `porte`, `idade` |
| `catalog_invalid.json` (2 itens ruins) | `CATALOG_INVALID` com 2 details e store **inalterado** |
| `catalog_with_adotado.json` | `ignorados=1` |

### 5.4b Fixtures (`tests/fixtures/`)

`catalog_5.json`, com ids fixos `p1`…`p5` (ordem lexicográfica conhecida):

| id | nome | especie | porte | sexo | idadeAnos | status | detalhe proposital |
|---|---|---|---|---|---|---|---|
| p1 | Rex | Cachorro | Medio | M | 4 | Disponivel | `ong.latitude/longitude` = −8.04/−34.90 (caminho do `raioKm`), castrado true, 2 vacinas |
| p2 | Luna | Gato | Pequeno | F | 2 | **Pendente** | prova que o `/match` exclui Pendente e o `/pets` inclui |
| p3 | Fredo | Coelho | Pequeno | M | **null** | Disponivel | idade ausente; `ong: null` |
| p4 | Spirit | Equino | Grande | M | 8 | Disponivel | `necessidadesEspeciais: "Requer medicamentos diários"` |
| p5 | Pipoca | Roedor | Pequeno | F | 1 | Disponivel | `raca: null`, `cor: null` |

| Arquivo | Conteúdo | Resultado esperado |
|---|---|---|
| `catalog_with_adotado.json` | os 5 acima + `p6` com `statusAnimal: "Adotado"` | `pets=5`, `ignorados=1` |
| `catalog_invalid.json` | os 5 acima, com `pets[1].porte = "medio"` e `pets[3].id = "p1"` (duplicado) | `422 CATALOG_INVALID`, exatamente 2 `details` (`pets[1].porte`, `pets[3].id`) |
| `catalog_6.json` (teste de reload) | os 5 + `p6` Cachorro Grande Disponivel | `/pets` total 6 |

### 5.5 Integração (sobe o binário com `--port 0`, lê a porta da stdout, cliente com socket cru)

| Cenário | Esperado |
|---|---|
| `GET /health` | 200, envelope, `pets=5` |
| `GET /pets`, `?especie=Gato`, `?limite=0` | 200 total 5 / filtrado / 422 |
| `GET /pets/<uuid>` / uuid inexistente | 200 / 404 |
| `POST /match` válido | 200. `score` inteiro em [0,100]; `scoreExato` não crescente; ≤ `limite` itens; nenhum `Pendente` no resultado; cada item com `pet` completo e `detalhes` coerentes com os campos preenchidos. Checa **invariantes**, não valores exatos (o modelo treinado e o `Matcher` padrão dão números diferentes) |
| `POST /match` com `text/plain`, JSON quebrado, CL 100 KB | 415, 400 (linha/coluna), 413 sem o servidor ler o corpo |
| Preflight `Origin: http://localhost:3000` | 204 + headers. `http://evil.com` → 403 |
| Erro 422 com origem permitida | headers CORS presentes |
| Reload: copia a fixture para um temp, adiciona um pet, `POST /catalog/reload` | 200, `/pets` total 6. Depois corrompe o arquivo → 422 e `/pets` continua com 6 |
| `MATCH_ADMIN_TOKEN=segredo123` | sem header → 401; header certo → 200 |
| Cliente fecha logo após enviar | servidor segue vivo (`/health` 200) |
| SIGINT com uma requisição pela metade | completa a requisição, recebe a resposta, processo sai com código 0 em < 2 s |
| `--port 70000`, catálogo inexistente | `exit 2`, `exit 1` |

### 5.6 Malformados / fuzz leve (`test_fuzz.cpp`)

- 30 requisições ruins feitas à mão (as da §5.3, agora pela rede): cada uma recebe uma resposta HTTP bem formada com status 4xx/5xx **ou** a conexão é fechada. Nunca trava, nunca derruba o servidor.
- Mutação aleatória com semente fixa (`std::mt19937{42}`), 2000 iterações sobre uma `POST /match` válida (inverter, inserir ou apagar bytes, truncar). Mesma propriedade. No fim, `GET /health` = 200. Roda sob ASan/UBSan.
- `json::parse` em 10 000 strings mutadas: só pode retornar ou lançar `ParseError`.

### 5.7 Concorrência / carga

| Teste | Esperado |
|---|---|
| 32 threads × 50 `POST /match` + 1 thread fazendo `POST /catalog/reload` a cada 10 ms | todas 200 (ou 409 no reload). Sem crash. **Limpo sob TSan** |
| `--threads 1 --queue 1` + 3 conexões abertas paradas | a 3ª conexão recebe 503 em < 100 ms |
| Opcional manual: `scripts/smoke.sh` e, se instalado, `ab -n 2000 -c 50 -p body.json -T application/json http://127.0.0.1:8080/match` | 0 falhas |

---

## 6. Consumo pelo front Next (não implementar aqui)

`.env.local` do bicho-capiba: `NEXT_PUBLIC_MATCH_API_URL=http://localhost:8080`

```ts
// src/hooks/MatchApi.tsx  — instância SEPARADA (a atual usa withCredentials: true e prefixo /api)
import axios from "axios";
const baseURL = (process.env.NEXT_PUBLIC_MATCH_API_URL || "http://localhost:8080").replace(/\/+$/, "");
export const matchApi = axios.create({ baseURL, timeout: 10000, withCredentials: false });

// src/services/Match/Match.tsx
export const fetchDreamMatches = async (sonho: DreamProfile, contexto?: UserContext, limite = 10) => {
  const { data } = await matchApi.post("/match", { sonho, contexto, limite });
  return data.result.resultados as MatchResult[];  // { pet, score, scoreExato, detalhes[], ... }
};
// contexto: montado a partir do usuário logado (possuiCriancas, possuiAnimais, areaExterna,
// experienciaComAnimais, tipoResidencia, tempoDisponivel, latitude/longitude → lat/lon como number)
// erro: (e as AxiosError).response?.data.error  → { code, message, details? }
```
O browser faz o preflight automaticamente (POST JSON). O `pet` tem o mesmo formato da `interface Animal` do front, então os cards podem ser reaproveitados. O front em produção não alcança `localhost`: o uso é para **demo local**, a menos que o servidor seja publicado (ver perguntas em aberto).

---

## 7. Explicando para a turma

**Ideia:** o express e o axios fazem muita coisa "por baixo dos panos". Aqui a gente escreveu cada peça na mão, em C++.

| No mundo Node | O que faz | Nosso equivalente em C++ |
|---|---|---|
| `http.createServer` / libuv | abre a porta e aceita conexões | `TcpListener` (`socket`, `bind`, `listen`, `accept`) |
| `app.listen(8080)` | começa a escutar | `main.cpp` + laço de `accept` com `poll` |
| llhttp (parser do Node) | transforma bytes em requisição | `http/Parser` (linha, headers, corpo) |
| `express.json({limit})` | lê o corpo e faz `JSON.parse` | `read_request` + `json::parse` + limite de 64 KiB |
| `JSON.parse` / `JSON.stringify` | texto ↔ objeto | `json::parse` / `json::dump` |
| `app.get('/pets/:id')`, `req.params` | escolhe a função pela rota | `Router` (404/405, `:id`) |
| `res.status(200).json(obj)` | monta a resposta | `Response::json(200, valor)` |
| `app.use(cors())` | libera o front de outro domínio | middleware `cors` + resposta ao `OPTIONS` |
| `morgan` | log de cada requisição | middleware `logging` |
| `(err, req, res, next)` | captura erros | middleware `errors` (`try/catch`) |
| Event loop (1 thread) | atende várias conexões | pool de threads (`mutex` + `condition_variable`) |
| `process.on('SIGINT')` | desliga com calma | `sigaction` + self-pipe + dreno do pool |
| axios (cliente) | faz as requisições | **continua sendo o axios do front**. Nos testes, o "cliente" é um socket cru |

**Caminho de uma requisição:** o browser manda os bytes → `accept` → a fila do pool → um worker lê os bytes até `\r\n\r\n` → o parser monta o `Request` → logging → cors → errors → router → o handler valida o JSON → a ML ordena os pets → `Response` vira texto → `send` → `close`.

**Por que é seguro:** tem limite de tamanho, limite de tempo, fila limitada, validação antes do trabalho caro, e o catálogo é trocado "de uma vez" (`shared_mutex`).

---

## 8. Ponto de integração com a `libmatch_ml` (alinhado ao PLANO-ML.md §6)

O servidor usa **só a fachada** `match::Matcher` (`#include "ml/matcher.hpp"`). Não chama `gower`/`knnSelect`/`LogisticRegression` diretamente.

```cpp
// startup (uma vez, antes do bind)
match::Matcher matcher;                                   // modelo padrão (treinado = false)
std::string erro;
if (file_exists(cfg.model_path) && !matcher.load(cfg.model_path, &erro)) { log(erro); return 1; }
// const daqui em diante: compartilhado por todas as threads, sem lock

// POST /match (depois da validação completa §2.5)
std::shared_ptr<const Catalog> cat = store.snapshot();
match::MatchQuery q = adapter::to_query(validated);       // normaliza strings, converte enums
match::MatchConfig cfg{ matcher.model().k, limite, matcher.model().alpha };
std::vector<match::MatchResult> rs = matcher.rank(cat->ml_pets, q, cfg);
json::Value out = adapter::to_json(rs, *cat, matcher.model());   // pet via cat->by_id[r.petId]
```

| Ponto do contrato | Lado do servidor | Status |
|---|---|---|
| `match::Pet` (id, especie, raca, cor, porte, sexo, idadeAnos, castrado, sociavel*, necessidadesEspeciais, numVacinas, status, lat, lon) | construído no load a partir de `PetRecord` (§2.2) | alinhado |
| `match::MatchQuery{sonho, contexto}` | JSON `sonho`/`contexto` (§2.5) com os mesmos nomes de campo | alinhado |
| Conversões do §1c do ML (espécie normalizada, residência, tempo, idade, status) | `Normalize` + `MlAdapter`. A idade é calculada pelo exportador do snapshot | alinhado |
| `rank` valida e lança `std::invalid_argument` ("servidor responde 400") | o servidor valida **antes** (as mesmas regras) e responde `422 VALIDATION_ERROR`. Se o `invalid_argument` escapar, também vira `422` | **reconciliar**: 400 → 422 |
| `rank` é `const` e reentrante (sem estado mutável, sem RNG) | chamado por N threads sem lock | **confirmar** com a ML |
| `MatchResult::petId` | `by_id` do snapshot | alinhado |
| `MatchResult::score` inteiro 0–100, ordem `scoreExato` desc + `petId` asc | repassado sem reordenar | alinhado |
| `raca`/`cor` "id em string" (PLANO-ML §1a) | o snapshot não tem ids de raça/cor (os numéricos estão ocultos no back). O servidor passa o **nome normalizado** dos dois lados, então a comparação por igualdade funciona do mesmo jeito | **reconciliar** (texto da ML) |
| `Pet::porte` não optional | catálogo exige `porte` | alinhado (o exportador descarta sem porte) |
| `Matcher::load` em falha mantém o modelo atual | o modelo é carregado só no startup. Não existe endpoint para recarregar | alinhado |
| `Model` (theta, bias, pesos, alpha, k, treinado, metricas) + `kFeatureNames` | `GET /model` (§2.4), com nomes em camelCase | alinhado |
| Include e target | `"ml/matcher.hpp"`, target `match_ml`. A ML sugere `target_link_libraries(server PRIVATE match_ml)`. Aqui é `bc_server_core PUBLIC match_ml` (os testes também linkam) | alinhado |

**Stub:** existiu só enquanto `src/ml` não tinha chegado e foi **removido** (Desvios 6). O CMake agora exige `src/ml` e para com `FATAL_ERROR` se ele não existir.

---

## 9. Ordem de implementação sugerida

| # | Marco | Pronto quando |
|---|---|---|
| 1 | Harness + `json` | testes da §5.2 verdes sob ASan |
| 2 | `parse_head` + `Router` + `Response` | §5.3/§5.4 (router) verdes |
| 3 | `Fd`/`Socket`/`ThreadPool`/sinais + `/health` | `curl localhost:8080/health` + SIGINT limpo |
| 4 | `Catalog` + `/pets` + `/catalog/reload` + fixtures + `data/catalog.json` | §5.4 (catálogo) + integração de reload |
| 5 | `Validation` + `/match` + `/model` + CORS (contra a ML real) | integração §5.5 completa |
| 6 | Fuzz + carga + TSan | §5.6/§5.7 verdes |
| 7 | `scripts/export-catalog.mjs` + `scripts/smoke.sh` | snapshot gerado a partir do back local |

---

## 10. Perguntas em aberto (para o orquestrador)

| # | Pergunta | Padrão adotado se ninguém decidir |
|---|---|---|
| 1 | O servidor C++ será publicado (Render/VPS) ou é só demo local? O front em produção não alcança `localhost` | demo local; bind `127.0.0.1` |
| 2 | Vacinas: o `GET /api/animals/:uuid` não faz preload de `vacinas`, então `numVacinas = 0` em todos e `querVacinado` penaliza todos igualmente. Adicionar `.preload('vacinas')` no back (fora deste repo) ou escrever as vacinas à mão no snapshot? | `vacinas: []` e documentado |
| 3 | O seed tem só 5 pets. Criar um `data/catalog.demo.json` com ~30 pets fictícios para a demo ficar interessante? | só os 5 do seed |
| 4 | Harness único: `tests/common/mini_test.hpp` (unindo o `mini_test.hpp` da ML com as macros do §5.1)? | sim; o primeiro módulo implementado cria |
| 5 | ML: `invalid_argument` → o servidor responde 422 (não 400); `raca`/`cor` por nome normalizado (não por id); confirmar que `Matcher::rank` é reentrante | como está no §8 |

---

## Desvios (implementação)

Escolhas mínimas feitas durante a implementação, onde o plano tinha um defeito, uma ambiguidade ou foi sobrescrito pelo orquestrador.

| # | Onde | Plano | Implementado | Motivo |
|---|---|---|---|---|
| 1 | §1.9 `--model` | padrão `data/model.txt` | padrão `models/match_model.txt` | decisão do orquestrador (é onde o `match_train` grava). Ausente → aviso + `Matcher()` padrão; existe e é inválido → `exit(1)` |
| 2 | §5.1 harness | `tests/common/mini_test.hpp` compartilhado com a ML | harness próprio em `tests/harness/Test.hpp` | decisão do orquestrador (a ML mantém `tests/ml/mini_test.hpp`) |
| 3 | §4/§5.1 argumentos | `server_integration_tests <binário> <fixtures>`, mas o `main` usa `argv[1]` como filtro | opções nomeadas `--server=`, `--fixtures=`, `--tmp=`, `--model=`; só um posicional sem `--` vira filtro; 0 testes rodados = falha | do jeito do plano, o path do binário viraria filtro, nenhum teste rodaria e o ctest ficaria verde |
| 4 | §4 nomes no ctest | `unit` / `integration` | `server_unit` / `server_integration` (+ `export_catalog` se houver `node`) | não colidir com o `match_ml_tests`; `ctest -R integration` continua valendo |
| 5 | §4 sanitizers | flags por alvo | `add_compile_options`/`add_link_options` globais **antes** do `add_subdirectory(src/ml)`, mais `-fno-sanitize-recover=undefined` | a lib de ML também é instrumentada, e UBSan aborta em vez de só imprimir. Warnings (`bc_warnings`) só nos alvos do servidor |
| 6 | §4/§8 stub | stub em `src/ml_stub` com fallback no CMake | stub **removido**, assim como a opção `BC_USE_ML_STUB`. `src/ml` é obrigatório (`FATAL_ERROR` se faltar). Os testes de integração usam o modelo real (`--model=models/match_model.txt` via ctest), e um teste usa um modelo inexistente (aviso + `Matcher` padrão) | decisão do orquestrador depois que a ML real chegou. Com o stub e o modelo presente, rodar com os argumentos padrão dava `exit 1` |
| 7 | §1.4 leitura | só `SO_RCVTIMEO` | `SO_RCVTIMEO` no accept **e** `poll` antes de cada `recv` com `min(5 s, prazo restante)` | o prazo total de 10 s fica exato (o teste com 200 ms passa), sem depender de redefinir o timeout do socket |
| 8 | §1.4 resposta de erro do parser | fecha depois de enviar | `shutdown(SHUT_WR)` + descarte de até 1 MiB por no máximo 200 ms, depois fecha | fechar com bytes não lidos gera RST e o cliente pode perder o `413`/`400`. Os bytes descartados nunca são acumulados |
| 9 | §1.10 sinais | não especificado para os workers | SIGINT/SIGTERM ficam bloqueados (`pthread_sigmask`) antes de criar o pool e desbloqueados só na thread principal | o sinal chega sempre ao `poll` do acceptor; os workers não tomam `EINTR` no meio de uma requisição |
| 10 | §2.3 regra 4 | campos de `ong` só lat/lon | `ong.nome/bairro/cidade` também validados (string ≤200 ou null); `images`/`vacinas` `null` = `[]`; `vacinas` com strings ≤100 | o plano não dizia o tipo; o C++ precisa saber antes de construir |
| 11 | §2.4 `/pets` | — | `especie=` vazio é ignorado; `offset` ≤ 1e9 | evitar 422 por parâmetro vazio vindo de formulário; teto para não estourar |
| 12 | §2.5 passo 6 | "o details lista as permitidas" | cada item inválido de `especies` vira um detail cujo `problema` termina com `permitidas: cachorro, coelho, ...` (nomes normalizados) | formato do `details` continua `{campo, problema}` |
| 13 | §2.7 exportador | descarta só pet sem porte | descarta (com aviso) qualquer pet que o validador C++ recusaria (sem porte, sexo inválido, id duplicado...) | um pet ruim não pode invalidar o snapshot inteiro no servidor |
| 14 | `data/catalog.json` | 5 pets do seed | nomes, espécies, raças, cores, fotos e ONGs do `seed_data.ts`; idade/sexo pela regra do seed (`idadesPossiveis[i]`, `i % 2`); porte/castrado/status escolhidos dentro do que o seed sorteia (o seed é aleatório); uuids fixos | o seed usa `Math.random()`, então não existe um snapshot "verdadeiro" |
| 15 | Testes | — | o cliente dos testes de integração usa uma porta local explícita (20000–47999) **só** quando o `connect` falha com `EADDRNOTAVAIL` | na máquina de dev, outro processo pode esgotar a faixa efêmera (49152–65535); sem o fallback os testes falham por causa do ambiente |
| 16 | §1.8 JSON | sem teto de membros | chave duplicada checada com `unordered_set` (O(1) amortizado). `ParseOptions` ganhou `max_object_members`/`max_array_items` (padrão: sem teto, usado no catálogo). O `POST /match` usa `kRequestParseOptions` = profundidade 64, **256 membros por objeto, 256 itens por array** → acima disso, `400 INVALID_JSON` | a checagem linear antiga custava O(n²): 96k chaves = 147 s de CPU num worker. O esquema mais largo usa 12 chaves e arrays de até 20 itens |
| 17 | §1.8 números | só overflow é erro | `errno == ERANGE` também é erro, então underflow (`1e-400` → 0) vira `ParseError` | não transformar um número em 0 em silêncio |
| 18 | §1.4 CR/LF soltos | detectados no `parse_head` (depois do `\r\n\r\n`) | também detectados **enquanto acumula** (só os bytes novos são lidos; um `\r` no fim de um pedaço é conferido com o próximo byte). Valem só até o fim do cabeçalho, porque o corpo pode ter LF | sem isso, `GET / HTTP/1.1\nHost: x\n\n` esperava 5 s e respondia 408 em vez de 400 |
| 19 | §1.4 Content-Length | > 18 caracteres → 413 | zeros à esquerda são ignorados antes do limite de tamanho; 413 só quando o valor numérico passa de `max_body` | `000…05` é um CL válido |
| 20 | §1.7 CORS | `Vary: Origin` só com origem permitida | `Vary: Origin` em **toda** resposta que passa pelo middleware `cors` (permitida, negada ou sem Origin, inclusive o 403 do preflight); `Allow-Origin` continua só para origem permitida | a resposta depende do Origin, então caches precisam do `Vary` |
| 21 | §2.5 `pet` | `by_id[petId]` | `petId` ausente do snapshot lança `std::logic_error` → `500 INTERNAL_ERROR` (detalhe só no log) | nunca responder 200 com `"pet": null` |
| 22 | §2.3 leitura do catálogo | confia no `stat` | leitura limitada (para em 16 MiB + 1 byte) | o arquivo pode crescer entre o `stat` e a leitura |
| 23 | §1.3 ThreadPool | — | o construtor captura a falha ao criar threads, faz `shutdown()` (join das já criadas) e relança | o destrutor não roda quando o construtor lança |
| 24 | §1.3 503 | escreve e fecha | escreve, depois `graceful_close` (shutdown(SHUT_WR) + descarte limitado a **50 ms** na thread do acceptor) | o 503 não se perde num RST |
| 25 | §2.1 `details` | sem teto documentado | `VALIDATION_ERROR`: teto de 50 details. `CATALOG_INVALID`: teto de 20. Quando o teto é atingido, o objeto `error` leva `"truncated": true` | o cliente sabe que existem mais erros do que os listados |
| 26 | Testes | — | `409 RELOAD_IN_PROGRESS` (o teste segura o `reload_mutex`), `503 CATALOG_EMPTY` (fixture `catalog_all_adotado.json`) e `500 INTERNAL_ERROR` (invariante quebrada / exceção no handler) cobertos em `tests/unit/test_handlers.cpp`; o 503 também pela rede | caminhos que a rede não provoca de forma determinística |

**Riscos aceitos (nits do audit, não corrigidos):**
- `constant_time_equals` vaza o **tamanho** do token esperado: o tempo depende de `b.size()`. O conteúdo não vaza, e o bind padrão é `127.0.0.1`.
- Bytes UTF-8 crus (e até UTF-8 inválido) vindos do cliente ou do catálogo podem ser ecoados nas mensagens de erro e no JSON de saída sem validação (o `dump` não valida UTF-8, §1.8).

**Builds fora da árvore:** use um diretório fora do repositório (ex.: `cmake -B /tmp/bc-build`) ou ignore `build*/` no `.gitignore`. Nenhum artefato gerado é versionado.
