import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { test } from 'node:test';
import config from '../astro.config.mjs';
import { editorPlan } from '../src/lib/editor-plan.mjs';

test('plan steps take their state and link from the snapshot', () => {
  const row = (id, workflow) => ({id, workflow, issue: 'https://github.com/example/' + id});
  const plan = editorPlan([row('DYN-P07-AC05-S02', 'Done'), row('DYN-P07-AC05-S03', 'Testing'), row('DYN-P07-AC05-S04', 'Backlog')]);
  assert.deepEqual(plan.map(step => step.style), ['done', 'testing', 'planned', 'planned']);
  assert.equal(plan[0].issue, 'https://github.com/example/DYN-P07-AC05-S02');
  assert.equal(plan[3].issue, null);
});

test('every tracked plan step exists in the committed snapshot', async () => {
  const snapshot = JSON.parse(await readFile(new URL('../public/data/roadmap.json', import.meta.url), 'utf8'));
  assert.equal(editorPlan(snapshot.items).filter(step => step.issue).length, 4);
});

test('the replaced window count matches the layout document', async () => {
  const layout = await readFile(new URL('../../docs/design/EDITOR_LAYOUT.md', import.meta.url), 'utf8');
  const {done, total} = editorPlan([])[2].count;
  assert.ok(layout.includes(`${total - done} of ${total} dialogs remain`));
});

test('former page addresses redirect', () => {
  assert.deepEqual(Object.keys(config.redirects).sort(), ['/changelog', '/community', '/features']);
});
