#!/usr/bin/env bash
# Curls de demonstração contra um match_server já rodando.
#   ./build/match_server --catalog data/catalog.json &
#   scripts/smoke.sh                       # usa http://127.0.0.1:8080
#   scripts/smoke.sh http://127.0.0.1:9000
# SMOKE_CURL_OPTS acrescenta opções ao curl (ex.: "--local-port 20000-21000" se a faixa efêmera estiver esgotada).
set -u
BASE="${1:-${MATCH_URL:-http://127.0.0.1:8080}}"
BASE="${BASE%/}"
read -r -a EXTRA <<< "${SMOKE_CURL_OPTS:-}"
FAILS=0
TMP="$(mktemp)"
trap 'rm -f "$TMP"' EXIT

# check <nome> <status esperado> <args do curl...>
check() {
  local name="$1" want="$2"
  shift 2
  local got
  got="$(curl -s ${EXTRA[@]+"${EXTRA[@]}"} -o "$TMP" -w '%{http_code}' "$@")"
  if [ "$got" = "$want" ]; then
    printf '[ok]    %-40s %s\n' "$name" "$got"
  else
    printf '[FALHA] %-40s esperado %s, veio %s\n' "$name" "$want" "$got"
    FAILS=$((FAILS + 1))
  fi
  head -c 300 "$TMP"
  printf '\n\n'
}

MATCH_BODY='{"sonho":{"especies":["Cachorro","Gato"],"portes":["Medio","Pequeno"],"idadeMin":0,"idadeMax":6,"castrado":"TantoFaz"},"contexto":{"possuiCriancas":true,"tipoResidencia":"apartamento","tempoDisponivel":"poucas-horas","lat":-8.05,"lon":-34.9},"limite":3}'

check "GET /health"                 200 "$BASE/health"
check "GET /pets"                   200 "$BASE/pets"
check "GET /pets?especie=gato"      200 "$BASE/pets?especie=gato"
check "GET /pets?limite=0"          422 "$BASE/pets?limite=0"
check "GET /pets/nao-existe"        404 "$BASE/pets/nao-existe"
check "GET /model"                  200 "$BASE/model"
check "POST /match"                 200 -X POST -H 'Content-Type: application/json' --data "$MATCH_BODY" "$BASE/match"
check "POST /match (text/plain)"    415 -X POST -H 'Content-Type: text/plain' --data "$MATCH_BODY" "$BASE/match"
check "POST /match (JSON quebrado)" 400 -X POST -H 'Content-Type: application/json' --data '{"sonho": }' "$BASE/match"
check "POST /match (422)"           422 -X POST -H 'Content-Type: application/json' --data '{"sonho":{"portes":["medio"]}}' "$BASE/match"
check "OPTIONS /match (preflight)"  204 -X OPTIONS -H 'Origin: http://localhost:3000' -H 'Access-Control-Request-Method: POST' "$BASE/match"
check "OPTIONS /match (evil.com)"   403 -X OPTIONS -H 'Origin: http://evil.com' -H 'Access-Control-Request-Method: POST' "$BASE/match"
check "POST /health (405)"          405 -X POST "$BASE/health"

if [ "$FAILS" -eq 0 ]; then
  echo "smoke: tudo ok"
else
  echo "smoke: $FAILS falha(s)"
fi
exit "$FAILS"
