import assert from 'node:assert/strict';
import { test } from 'node:test';
import { phaseProgress } from '../src/lib/phase-progress.mjs';

const item = (kind, id, workflow, verification) => ({kind, id, workflow, verification});
const phase = (id, workflow) => item('phase', id, workflow);
const gate = workflow => item('gate', 'GATE', workflow);
const packaging = (workflow, verification) => item('task', 'DYN-P11-PLAN02', workflow, verification);

test('counts phases only, floors the percentage, and identifies all active phases', () => {
  const rows = [
    phase('P1', 'Done'), phase('P2', 'Done'), phase('P3', 'In Progress'),
    phase('P4', 'Testing'), phase('P5', 'Backlog'), gate('Done'), packaging('Done', 'PASS'),
  ];
  const result = phaseProgress(rows);
  assert.equal(result.completed, 2);
  assert.equal(result.total, 5);
  assert.equal(result.percentage, 40);
  assert.deepEqual(result.active.map(row => row.id), ['P3', 'P4']);
  assert.equal(phaseProgress([...rows, phase('P6', 'Backlog')]).percentage, 33);
});

test('requires closed gates and verified packaging before showing 100%', () => {
  const done = phase('P1', 'Done');
  for (const rows of [
    [done], [done, gate('Done')], [done, gate('Blocked'), packaging('Done', 'PASS')],
    [done, gate('Done'), packaging('Done', 'PARTIAL')],
    [done, gate('Done'), packaging('Testing', 'PASS')],
  ]) {
    const result = phaseProgress(rows);
    assert.equal(result.percentage, 99);
    assert.equal(result.awaitingReleaseGates, true);
  }
  assert.equal(phaseProgress([done, gate('Done'), packaging('Done', 'PASS')]).percentage, 100);
  assert.equal(phaseProgress([]).percentage, 0);
});
