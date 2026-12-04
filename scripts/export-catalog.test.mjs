import test from 'node:test';
import assert from 'node:assert/strict';
import { readFile, mkdtemp, rm } from 'node:fs/promises';
import { spawn } from 'node:child_process';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

import { exportCatalog, idadeAnos, nameOf, parseArgs, toFlag, transformAnimal } from './export-catalog.mjs';

const here = path.dirname(fileURLToPath(import.meta.url));
const recorded = JSON.parse(await readFile(path.join(here, '../tests/fixtures/back_api/recorded.json'), 'utf8'));
const NOW = new Date('2026-11-25T12:00:00Z');

function fakeFetch(calls) {
  return async (url) => {
    calls.push(url);
    const body = recorded[url];
    return { ok: body !== undefined, status: body ? 200 : 404, json: async () => body };
  };
}

test('parseArgs valida antes de qualquer I/O', () => {
  assert.deepEqual(parseArgs(['--api', 'http://x:3333/', '--out=a.json']).errors, []);
  assert.equal(parseArgs(['--api', 'http://x:3333/']).api, 'http://x:3333');
  assert.ok(parseArgs(['--api', 'ftp://x']).errors.length);
  assert.ok(parseArgs(['--api', 'nao e url']).errors.length);
  assert.ok(parseArgs(['--out', 'a.txt']).errors.length);
  assert.ok(parseArgs(['--bogus']).errors.length);
  assert.ok(parseArgs(['--api']).errors.length);
});

test('conversões: nameOf, toFlag, idadeAnos', () => {
  assert.equal(nameOf({ nome: 'Gato' }), 'Gato');
  assert.equal(nameOf('Gato'), 'Gato');
  assert.equal(nameOf(null), null);
  assert.equal(toFlag(1), true);
  assert.equal(toFlag('0'), false);
  assert.equal(toFlag(null), null);
  assert.equal(toFlag('talvez'), null);
  assert.equal(idadeAnos({ dataNascimento: '2022-11-25' }, NOW), 4);
  assert.equal(idadeAnos({ idade: '6 meses' }, NOW), 0.5);
  assert.equal(idadeAnos({ idade: '2 anos' }, NOW), 2);
  assert.equal(idadeAnos({ idade: 'filhote' }, NOW), null);
  assert.equal(idadeAnos({ idade: '99' }, NOW), null);
});

test('transformAnimal: lat/lon string -> número, fotos, flags 0/1', () => {
  const p = transformAnimal(recorded['http://back.test/api/animals/u-rex'].result, NOW);
  assert.equal(p.id, 'u-rex');
  assert.equal(p.especie, 'Cachorro');
  assert.equal(p.raca, 'Sem Raça Definida');
  assert.equal(p.cor, 'Caramelo');
  assert.equal(p.castrado, true);
  assert.equal(p.sociavelPessoa, false);
  assert.equal(p.idadeAnos, 4);
  assert.deepEqual(p.images, ['https://img.example/rex1.webp']);
  assert.deepEqual(p.vacinas, []);
  assert.equal(p.ong.latitude, -8.046);
  const l = transformAnimal(recorded['http://back.test/api/animals/u-luna'].result, NOW);
  assert.equal(l.statusAnimal, 'Pendente');
  assert.equal(l.sociavelAnimal, true);
  assert.equal(l.necessidadesEspeciais, null);
  assert.equal(l.ong.latitude, null);
  assert.equal(l.idadeAnos, 0.5);
});

test('exportCatalog: pagina, descarta pet sem porte e grava de forma atômica', async () => {
  const dir = await mkdtemp(path.join(os.tmpdir(), 'bc-export-'));
  const out = path.join(dir, 'catalog.json');
  const calls = [];
  const logs = [];
  const r = await exportCatalog({ api: 'http://back.test', out, fetchImpl: fakeFetch(calls), now: NOW, log: (m) => logs.push(m) });
  assert.deepEqual(r, { pets: 2, descartados: 1, uuids: 3 });
  assert.equal(calls.length, 5);  // 2 páginas + 3 detalhes
  assert.ok(logs.some((m) => m.includes('u-semporte') && m.includes('sem porte')));
  const snap = JSON.parse(await readFile(out, 'utf8'));
  assert.equal(snap.version, 1);
  assert.equal(snap.source, 'api');
  assert.equal(snap.generatedAt, '2026-11-25T12:00:00Z');
  assert.deepEqual(snap.pets.map((p) => p.id), ['u-rex', 'u-luna']);

  if (process.env.MATCH_SERVER) {
    // O snapshot precisa passar no validador C++: o servidor só imprime "ouvindo em" se o catálogo carregou.
    const line = await new Promise((resolve, reject) => {
      const child = spawn(process.env.MATCH_SERVER, ['--catalog', out, '--port', '0', '--model', path.join(dir, 'nenhum.txt')]);
      let buf = '';
      const timer = setTimeout(() => {
        child.kill('SIGKILL');
        reject(new Error('timeout'));
      }, 20000);
      child.stdout.on('data', (d) => {
        buf += d;
        if (buf.includes('\n')) {
          clearTimeout(timer);
          child.kill('SIGINT');
          resolve(buf.split('\n')[0]);
        }
      });
      child.on('exit', (code) => {
        clearTimeout(timer);
        if (!buf) reject(new Error(`match_server saiu com ${code} sem ouvir`));
      });
    });
    assert.match(line, /^ouvindo em http:\/\/127\.0\.0\.1:\d+$/);
  }
  await rm(dir, { recursive: true, force: true });
});

test('exportCatalog: diretório inexistente falha antes de qualquer requisição', async () => {
  const calls = [];
  await assert.rejects(
    exportCatalog({ api: 'http://back.test', out: '/nao/existe/catalog.json', fetchImpl: fakeFetch(calls), now: NOW }),
    /diretório de saída não existe/,
  );
  assert.equal(calls.length, 0);
});

test('exportCatalog: erro HTTP no meio não grava nada', async () => {
  const dir = await mkdtemp(path.join(os.tmpdir(), 'bc-export-'));
  const out = path.join(dir, 'catalog.json');
  const broken = async (url) => (url.includes('u-luna') ? { ok: false, status: 500, json: async () => ({}) } : fakeFetch([])(url));
  await assert.rejects(exportCatalog({ api: 'http://back.test', out, fetchImpl: broken, now: NOW, log: () => {} }), /HTTP 500/);
  await assert.rejects(readFile(out), /ENOENT/);
  await rm(dir, { recursive: true, force: true });
});
