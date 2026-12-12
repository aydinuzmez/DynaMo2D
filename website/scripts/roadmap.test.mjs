import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { test } from 'node:test';
import { setTimeout as wait } from 'node:timers/promises';
import Ajv from 'ajv';
import { JSDOM } from 'jsdom';

const read = (path) => readFile(new URL(path, import.meta.url), 'utf8');
const snapshot = JSON.parse(await read('../public/data/roadmap.json'));
const schema = JSON.parse(await read('../roadmap.schema.json'));
const source = await read('../src/scripts/roadmap.js');
const valid = new Ajv({allErrors: true}).compile(schema);
const items = new Map(snapshot.items.map(row => [row.id, row]));

test('snapshot schema, inventory, hierarchy and explicit verification', () => {
  assert.ok(valid(snapshot), JSON.stringify(valid.errors));
  assert.equal(snapshot.items.length, 276);
  assert.equal(items.size, 276);
  for (const [kind,count] of [['phase',14],['milestone',30],['task',189],['subtask',39]]) {
    assert.equal(snapshot.items.filter(row => row.kind === kind).length,count);
  }
  assert.equal(snapshot.items.filter(row => row.parent).length, 258);
  assert.equal(snapshot.items.reduce((n,row) => n + row.depends_on.length,0),6);
  for (const row of snapshot.items) {
    if (row.parent) assert.ok(items.get(row.parent));
    if (row.milestone) assert.equal(items.get(row.milestone_key).milestone,row.milestone);
    for (const id of row.depends_on) assert.ok(items.get(id));
  }
  const phase7 = snapshot.items.filter(row => /^DYN-P07-AC\d{2}$/.test(row.id));
  for (const [state,count] of [['PASS',13],['PARTIAL',25],['NOT VERIFIED',2]]) {
    assert.equal(phase7.filter(row=>row.verification===state).length,count);
  }
  assert.equal(items.get('DYN-CI-WINDOWS-BOOTSTRAP').verification,'FAIL');
  const bad = structuredClone(snapshot);
  bad.items[0].workflow = 'Imagined';
  assert.equal(valid(bad),false);
});

async function mount(data, suffix = '') {
  const dom = new JSDOM(`<section id="roadmap" data-source="/DynaMo2D/data/roadmap.json">
  <div class="view-switch"><button value="tree"></button><button value="board"></button><button value="list"></button><button value="timeline"></button></div>
  <input id="find-task"><select data-filter="workflow"><option value="">All</option></select>
  <p id="result-count"></p><div id="results"></div></section><span id="freshness"></span><div id="progress"></div>`,
  {url: 'https://aydinuzmez.github.io/DynaMo2D/roadmap/' + suffix, runScripts: 'outside-only'});
  dom.window.fetch = async (url) => {
    assert.equal(url,'/DynaMo2D/data/roadmap.json');
    return {ok:!!data,json:async () => structuredClone(data)};
  };
  dom.window.CSS ??= {};
  dom.window.CSS.escape ??= id=>id;
  const begin = performance.now();
  dom.window.eval(source);
  await wait(0);
  return [dom, performance.now()-begin];
}

test('hierarchy deep link, filter, pagination and hostile description rendered as text', async (t) => {
  const data = structuredClone(snapshot);
  const mode = data.items.find(row => row.id==='DYN-P07-MODE-WORKSPACE');
  mode.summary='<img src=x onerror=alert(1)>' + ' long description'.repeat(100);
  const [dom, ms] = await mount(data, '?task='+mode.id);
  t.diagnostic(`276-record DOM initialization: ${ms.toFixed(1)} ms (jsdom)`);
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
  t.diagnostic(`2,276 records: initial ${time.toFixed(1)} ms, Kanban render ${(performance.now()-start).toFixed(1)} ms (jsdom)`);
  assert.ok(document.querySelectorAll('.lane details').length <= 18*6);
  dom.window.close();
});
