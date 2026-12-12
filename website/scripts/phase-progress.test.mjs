import assert from 'node:assert/strict';
import { test } from 'node:test';
import { activePhaseProgress, currentDevelopment, phaseProgress } from '../src/lib/phase-progress.mjs';

const item = (kind, id, workflow, verification) => ({kind, id, workflow, verification, scope: 'Core', release: 'v1.0'});
const phase = (id, workflow) => item('phase', id, workflow);
const gate = workflow => ({...item('gate', 'GATE', workflow), release_blocker: 'Yes'});
const packaging = (workflow, verification) => ({...item('task', 'DYN-P11-PLAN02', workflow, verification), release_blocker: 'Yes'});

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

test('counts applicable acceptance criteria in the active phase hierarchy', () => {
  const active = phase('DYN-P42', 'Testing');
  const milestone = {...item('milestone', 'M'), parent: active.id};
  const criteria = ['PASS', 'PARTIAL', 'NOT VERIFIED', 'NOT APPLICABLE', 'FAIL', null]
    .map((state, index) => ({...item('task', `${active.id}-AC${index + 1}`, 'Testing', state), parent: 'M'}));
  const result = activePhaseProgress([active, milestone, ...criteria,
    {...item('task', 'DYN-P42-other', 'Done', 'PASS'), parent: 'M'},
    {...item('task', 'DYN-P01-AC01', 'Done', 'PASS'), parent: 'M'},
  ], active);
  assert.equal(result.total, 5);
  assert.equal(result.percentage, 20);
  assert.deepEqual(result.segments.map(segment => segment.count), [1, 1, 2, 1]);
});

test('falls back to tracked task completion and excludes subtasks', () => {
  const active = phase('DYN-P08', 'In Progress');
  const tasks = [
    {...item('task', 'TASK1', 'Done'), parent: active.id},
    {...item('task', 'TASK2', 'Testing'), parent: active.id},
    {...item('subtask', 'SUB', 'Done'), parent: 'TASK2'},
  ];
  const result = activePhaseProgress([active, ...tasks], active);
  assert.equal(result.label, 'Tracked tasks done');
  assert.equal(result.total, 2);
  assert.equal(result.percentage, 50);
  assert.deepEqual(result.segments.map(segment => segment.count), [1, 1]);
  assert.equal(activePhaseProgress([active], active).total, 0);
});

test('preserves fractional acceptance progress', () => {
  const active = phase('DYN-P42', 'Testing');
  const criteria = Array.from({length: 40}, (_, index) => ({
    ...item('task', `${active.id}-AC${index + 1}`, 'Testing', index < 13 ? 'PASS' : 'PARTIAL'),
    parent: active.id,
  }));
  assert.equal(activePhaseProgress([active, ...criteria], active).percentage, 32.5);
});

test('mixed phases complete against applicable verified Core blockers only', () => {
  const mixed = phase('DYN-P42', 'Testing');
  const optionalPhase = {...phase('DYN-P43', 'Backlog'), scope: 'Future', release: 'Post-v1.0'};
  const required = {...item('task', 'DYN-P42-AC01', 'Done', 'PASS'), parent: mixed.id, release_blocker: 'Yes'};
  const optional = {...item('task', 'DYN-P42-AC02', 'Backlog', 'NOT VERIFIED'), parent: mixed.id, scope: 'Future', release: 'Post-v1.0'};
  const research = {...item('subtask', 'R1', 'Backlog'), parent: required.id, scope: 'R&D', release: 'TBD'};
  const rows = [mixed, optionalPhase, required, optional, research, gate('Done')];
  assert.equal(phaseProgress(rows).percentage, 100);
  assert.equal(phaseProgress(rows).total, 1);
  assert.deepEqual(currentDevelopment(rows), []);
  assert.deepEqual(currentDevelopment([...rows, {...research, workflow: 'Testing'}]).map(row => row.id), ['R1']);
  assert.equal(activePhaseProgress(rows, mixed, true).percentage, 100);
  assert.equal(activePhaseProgress(rows, mixed).percentage, 50);
  assert.equal(phaseProgress(rows.map(row => row === required ? {...row, verification: 'PARTIAL'} : row)).completed, 0);
});
