import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { test } from 'node:test';
import { setTimeout as wait } from 'node:timers/promises';
import Ajv from 'ajv';
import { activePhaseProgress, phaseProgress } from '../src/lib/phase-progress.mjs';
import { JSDOM } from 'jsdom';

const read = (path) => readFile(new URL(path, import.meta.url), 'utf8');
const snapshot = JSON.parse(await read('../public/data/roadmap.json'));
const schema = JSON.parse(await read('../roadmap.schema.json'));
const source = (await read('../src/scripts/roadmap.js')).replace(/^import .*;\n/, '');
const valid = new Ajv({allErrors: true}).compile(schema);
const items = new Map(snapshot.items.map(row => [row.id, row]));

test('snapshot schema, synchronized inventory and hierarchy', async () => {
  const mapping = JSON.parse(await read('../../docs/development/github-roadmap-mapping.json'));
  assert.ok(valid(snapshot), JSON.stringify(valid.errors));
  assert.equal(items.size, snapshot.items.length);
  assert.deepEqual([...items.keys()].sort(), Object.keys(mapping.issues).sort());
  for (const row of snapshot.items) {
    assert.equal(row.parent, mapping.issues[row.id].parent);
    assert.equal(row.issue, mapping.issues[row.id].html_url);
    if (row.parent) assert.ok(items.get(row.parent));
    if (row.milestone) assert.equal(items.get(row.milestone_key).milestone, row.milestone);
    for (const id of row.depends_on) assert.ok(items.get(id));
  }
  const bad = structuredClone(snapshot);
  bad.items[0].workflow = 'Imagined';
  assert.equal(valid(bad), false);
});

async function mount(data, suffix = '') {
  const dom = new JSDOM(`<section id="roadmap" data-source="/DynaMo2D/data/roadmap.json">
  <div class="view-switch"><button value="tree"></button><button value="board"></button><button value="list"></button><button value="timeline"></button></div>
  <input id="find-task"><select data-filter="scope"><option value="">All</option><option value="Core">Core</option><option value="Future">Future</option><option value="R&amp;D">R&amp;D</option></select><select data-filter="workflow"><option value="">All</option></select>
  <p id="result-count"></p><div id="results"></div></section><span id="freshness"></span><div id="progress"></div>`,
  {url: 'https://aydinuzmez.github.io/DynaMo2D/roadmap/' + suffix, runScripts: 'outside-only'});
  dom.window.fetch = async (url) => {
    assert.equal(url,'/DynaMo2D/data/roadmap.json');
    return {ok:!!data,json:async () => structuredClone(data)};
  };
  dom.window.CSS ??= {};
  dom.window.CSS.escape ??= id=>id;
  const begin = performance.now();
  Object.assign(dom.window, { activePhaseProgress, phaseProgress });
  dom.window.eval(source);
  await wait(0);
  return [dom, performance.now()-begin];
}

test('hierarchy deep link, filter, pagination and hostile description rendered as text', async (t) => {
  const data = structuredClone(snapshot);
  const mode = data.items.find(row => row.id==='DYN-P07-MODE-WORKSPACE');
  mode.summary='<img src=x onerror=alert(1)>' + ' long description'.repeat(100);
  const [dom, ms] = await mount(data, '?task='+mode.id);
  t.diagnostic(`${data.items.length}-record DOM initialization: ${ms.toFixed(1)} ms (jsdom)`);
  const d=dom.window.document;
  assert.ok(d.querySelector('[data-row="'+mode.id+'"]').open);
  assert.equal(d.querySelector('#results img'),null);
  assert.match(d.querySelector('[data-row="'+mode.id+'"]').textContent, /onerror=alert/);
  const button = d.querySelector('button[value="board"]');
  button.click();
  assert.equal(button.getAttribute('aria-pressed'),'true');
  assert.equal(d.querySelectorAll('.lane').length,6);
  const lane=d.querySelector('.lane button:not([hidden])').parentElement;
  const original=lane.querySelectorAll('details').length;
  lane.querySelector('button').click();
  assert.ok(lane.querySelectorAll('details').length>original);
  d.querySelector('button[value="list"]').click();
  const search=d.querySelector('#find-task');
  search.value='no such task string';
  search.dispatchEvent(new dom.window.Event('input'));
  await wait(110);
  assert.match(d.querySelector('#result-count').textContent,/No matching/);
  assert.ok(d.querySelector('button[value="timeline"]').hidden);
  dom.window.close();
});

test('missing or malformed snapshot displays source fallback', async () => {
  for (const fixture of [null, {schema_version: 99, items: []}]) {
    const [dom] = await mount(fixture);
    assert.match(dom.window.document.querySelector('#result-count').textContent,/unavailable/);
    dom.window.close();
  }
});

test('large synthetic inventory bounds initial Kanban card count', async (t) => {
  const data = structuredClone(snapshot);
  const task = data.items.find(row => row.kind === 'task');
  for (let n = 0; n < 2000; n++) data.items.push({...task, id: 'DYN-SYNTH-' + n});
  const [dom, time] = await mount(data);
  const document = dom.window.document;
  const start = performance.now();
  document.querySelector('button[value="board"]').click();
  t.diagnostic(`${data.items.length} records: initial ${time.toFixed(1)} ms, Kanban render ${(performance.now()-start).toFixed(1)} ms (jsdom)`);
  assert.ok(document.querySelectorAll('.lane details').length <= 18*6);
  dom.window.close();
});

test('release scope filters hierarchy, board and list without treating ancestors as matches', async () => {
  const [dom] = await mount(snapshot);
  const document = dom.window.document;
  const scope = document.querySelector('[data-filter="scope"]');
  const choose = value => {
    scope.value = value;
    scope.dispatchEvent(new dom.window.Event('change'));
  };
  const research = snapshot.items.find(row => row.scope === 'R&D' && row.kind === 'task');
  const selector = '[data-row="' + research.id + '"]';
  choose('R&D');
  assert.ok(document.querySelector(selector));
  for (const view of ['board', 'list']) {
    document.querySelector('button[value="' + view + '"]').click();
    assert.ok(document.querySelector(selector));
    choose('Core');
    assert.equal(document.querySelector(selector), null);
    choose('R&D');
  }
  dom.window.close();
});

test('public blockers link to GitHub without adding roadmap records', async () => {
  const data = structuredClone(snapshot);
  const row = data.items.find(item => item.issue.endsWith('/194'));
  const blocker = 'https://github.com/aydinuzmez/DynaMo2D/issues/309';
  const external = 'https://github.com/example/project/issues/42';
  row.public_blockers = [blocker, external];
  assert.ok(valid(data), JSON.stringify(valid.errors));
  row.public_blockers.push('javascript:alert(1)');
  assert.equal(valid(data), false);
  const [dom] = await mount(data, '?task=' + row.id);
  const detail = dom.window.document.querySelector('[data-row="' + row.id + '"]');
  assert.match(detail.textContent, /Blocking issues outside the roadmap/);
  assert.ok(detail.querySelector('a[href="' + blocker + '"]'));
  assert.ok(detail.querySelector('a[href="' + external + '"]'));
  assert.equal(detail.querySelector('a[href^="javascript:"]'), null);
  assert.equal(data.items.length, snapshot.items.length);
  dom.window.close();
});
