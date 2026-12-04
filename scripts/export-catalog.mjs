#!/usr/bin/env node
// Gera data/catalog.json a partir do back Adonis. Node 18+, sem dependências.
import { stat, writeFile, rename, unlink } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const USAGE = 'uso: node scripts/export-catalog.mjs --api http://localhost:3333 --out data/catalog.json';

export function parseArgs(argv) {
  const opts = { api: 'http://localhost:3333', out: 'data/catalog.json' };
  const errors = [];
  for (let i = 0; i < argv.length; i++) {
    const a = argv[i];
    if (a === '-h' || a === '--help') return { help: true, errors: [] };
    const m = /^--(api|out)(?:=(.*))?$/.exec(a);
    if (!m) {
      errors.push(`argumento desconhecido: ${a}`);
      continue;
    }
    const value = m[2] !== undefined ? m[2] : argv[++i];
    if (value === undefined || value === '') {
      errors.push(`--${m[1]} precisa de um valor`);
      continue;
    }
    opts[m[1]] = value;
  }
  let url;
  try {
    url = new URL(opts.api);
  } catch {
    errors.push(`--api inválida: ${opts.api}`);
  }
  if (url && url.protocol !== 'http:' && url.protocol !== 'https:') errors.push('--api deve ser http(s)://');
  if (!opts.out.endsWith('.json')) errors.push('--out deve terminar em .json');
  return { ...opts, api: opts.api.replace(/\/+$/, ''), errors };
}

// Igual ao nameOf do front: aceita a string ou o objeto { nome }.
export function nameOf(v) {
  if (v === null || v === undefined) return null;
  if (typeof v === 'string') return v.trim() === '' ? null : v.trim();
  if (typeof v === 'object' && typeof v.nome === 'string' && v.nome.trim() !== '') return v.nome.trim();
  return null;
}

// Igual ao toFlag do front: 0/1, "0"/"1", true/false, "true"/"false"; o resto vira null.
export function toFlag(v) {
  if (v === true || v === 1 || v === '1' || v === 'true') return true;
  if (v === false || v === 0 || v === '0' || v === 'false') return false;
  return null;
}

export function toFiniteOrNull(v) {
  if (v === null || v === undefined || v === '') return null;
  const n = Number(v);
  return Number.isFinite(n) ? n : null;
}

const pick = (obj, ...keys) => {
  for (const k of keys) if (obj[k] !== undefined) return obj[k];
  return undefined;
};

// dataNascimento -> (agora - data)/365.25 com 1 casa; senão o 1º número do texto `idade`
// (se o texto contém "mes", divide por 12). Fora de [0, 40] ou falha -> null.
export function idadeAnos(animal, now) {
  const nasc = pick(animal, 'dataNascimento', 'data_nascimento');
  let anos = null;
  if (typeof nasc === 'string' && nasc.trim() !== '') {
    const t = Date.parse(nasc);
    if (Number.isFinite(t)) anos = (now.getTime() - t) / (365.25 * 24 * 3600 * 1000);
  }
  if (anos === null && animal.idade !== undefined && animal.idade !== null) {
    const texto = String(animal.idade).toLowerCase();
    const m = /(\d+(?:[.,]\d+)?)/.exec(texto);
    if (m) {
      anos = Number(m[1].replace(',', '.'));
      if (texto.includes('mes')) anos /= 12;
    }
  }
  if (anos === null || !Number.isFinite(anos)) return null;
  anos = Math.round(anos * 10) / 10;
  return anos >= 0 && anos <= 40 ? anos : null;
}

const str = (v, max) => (typeof v === 'string' && v.length <= max ? v : null);

export function transformAnimal(a, now) {
  const ong = a.ong && typeof a.ong === 'object' ? a.ong : null;
  const lat = ong ? toFiniteOrNull(ong.latitude) : null;
  const lon = ong ? toFiniteOrNull(ong.longitude) : null;
  const fotos = Array.isArray(a.fotos) ? a.fotos : Array.isArray(a.images) ? a.images : [];
  const nec = pick(a, 'necessidadesEspeciais', 'necessidades_especiais');
  return {
    id: a.uuid ?? a.id,
    nome: a.nome,
    especie: nameOf(a.especie),
    raca: nameOf(a.raca),
    cor: nameOf(a.cor),
    sexo: a.sexo,
    porte: a.porte ?? null,
    idadeAnos: idadeAnos(a, now),
    castrado: toFlag(a.castrado),
    sociavelAnimal: toFlag(pick(a, 'sociavelAnimal', 'sociavel_animal')),
    sociavelPessoa: toFlag(pick(a, 'sociavelPessoa', 'sociavel_pessoa')),
    necessidadesEspeciais: typeof nec === 'string' && nec.trim() !== '' ? nec.trim() : null,
    statusAnimal: pick(a, 'statusAnimal', 'status_animal'),
    images: fotos
      .map((f) => (typeof f === 'string' ? f : f && f.url))
      .filter((u) => typeof u === 'string' && /^https?:\/\//.test(u) && u.length <= 2048)
      .slice(0, 10),
    // O show do back não faz preload de vacinas: sempre [].
    vacinas: [],
    ong: ong
      ? {
          nome: str(ong.nome, 200),
          bairro: str(ong.bairro, 200),
          cidade: str(ong.cidade, 200),
          latitude: lat !== null && lat >= -90 && lat <= 90 ? lat : null,
          longitude: lon !== null && lon >= -180 && lon <= 180 ? lon : null,
        }
      : null,
  };
}

// Mesmas regras obrigatórias do validador C++ (Catalog.cpp). Retorna a lista de problemas.
export function validatePet(p) {
  const probs = [];
  const len = (s, min, max) => typeof s === 'string' && s.length >= min && s.length <= max;
  if (!len(p.id, 1, 64)) probs.push('id ausente ou com mais de 64 caracteres');
  if (!len(p.nome, 1, 100)) probs.push('nome ausente ou com mais de 100 caracteres');
  if (!len(p.especie, 1, 50)) probs.push('especie ausente');
  if (p.raca !== null && !len(p.raca, 0, 50)) probs.push('raca com mais de 50 caracteres');
  if (p.cor !== null && !len(p.cor, 0, 50)) probs.push('cor com mais de 50 caracteres');
  if (!['M', 'F'].includes(p.sexo)) probs.push(`sexo inválido (${p.sexo})`);
  if (!['Pequeno', 'Medio', 'Grande'].includes(p.porte)) probs.push('sem porte');
  if (!['Disponivel', 'Adotado', 'Pendente'].includes(p.statusAnimal)) probs.push(`statusAnimal inválido (${p.statusAnimal})`);
  if (p.necessidadesEspeciais !== null && !len(p.necessidadesEspeciais, 0, 200)) probs.push('necessidadesEspeciais longa demais');
  return probs;
}

async function fetchJson(fetchImpl, url) {
  const res = await fetchImpl(url, { headers: { accept: 'application/json' }, signal: AbortSignal.timeout(15000) });
  if (!res.ok) throw new Error(`GET ${url} -> HTTP ${res.status}`);
  const body = await res.json();
  if (!body || body.status !== 'OK') throw new Error(`GET ${url} -> envelope inesperado`);
  return body;
}

export async function exportCatalog({ api, out, fetchImpl = globalThis.fetch, now = new Date(), log = console.error }) {
  const dir = path.dirname(path.resolve(out));
  const st = await stat(dir).catch(() => null);
  if (!st || !st.isDirectory()) throw new Error(`diretório de saída não existe: ${dir}`);

  const uuids = [];
  for (let page = 1, last = 1; page <= last; page++) {
    const body = await fetchJson(fetchImpl, `${api}/api/animals?page=${page}&limit=100`);
    last = Number(body.pagination?.lastPage ?? 1);
    if (!Number.isInteger(last) || last < 1 || last > 1000) throw new Error(`pagination.lastPage inválido: ${last}`);
    for (const a of body.result ?? []) if (a && typeof a.uuid === 'string') uuids.push(a.uuid);
  }

  const details = [];
  for (const uuid of uuids) {
    const body = await fetchJson(fetchImpl, `${api}/api/animals/${encodeURIComponent(uuid)}`);
    details.push(Array.isArray(body.result) ? body.result[0] : body.result);
  }

  const pets = [];
  const seen = new Set();
  let descartados = 0;
  for (const d of details) {
    const p = transformAnimal(d ?? {}, now);
    const probs = validatePet(p);
    if (!probs.length && seen.has(p.id)) probs.push('id duplicado');
    if (probs.length) {
      descartados++;
      log(`aviso: pet ${p.id ?? '?'} (${p.nome ?? '?'}) descartado: ${probs.join('; ')}`);
      continue;
    }
    seen.add(p.id);
    pets.push(p);
  }
  const snapshot = {
    version: 1,
    generatedAt: now.toISOString().replace(/\.\d{3}Z$/, 'Z'),
    source: 'api',
    pets,
  };

  const tmp = `${out}.tmp-${process.pid}`;
  try {
    await writeFile(tmp, JSON.stringify(snapshot, null, 2) + '\n', 'utf8');
    await rename(tmp, out);
  } catch (e) {
    await unlink(tmp).catch(() => {});
    throw e;
  }
  return { pets: pets.length, descartados, uuids: uuids.length };
}

async function main() {
  const opts = parseArgs(process.argv.slice(2));
  if (opts.help) {
    console.log(USAGE);
    return 0;
  }
  if (opts.errors.length) {
    for (const e of opts.errors) console.error(e);
    console.error(USAGE);
    return 2;
  }
  try {
    const r = await exportCatalog(opts);
    console.error(`ok: ${r.pets} pets gravados em ${opts.out} (${r.descartados} descartados, ${r.uuids} na API)`);
    return 0;
  } catch (e) {
    console.error(`erro: ${e.message}`);
    return 1;
  }
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  main().then((code) => process.exit(code));
}
