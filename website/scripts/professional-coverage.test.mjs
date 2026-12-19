import assert from 'node:assert/strict';
import { access, readFile } from 'node:fs/promises';
import { test } from 'node:test';
import { phaseProgress, professionalCoverage, releaseReadiness } from '../src/lib/phase-progress.mjs';

const root = new URL('../../', import.meta.url);
const json = async name => JSON.parse(await readFile(new URL(name, root), 'utf8'));
const audit = await json('docs/development/professional-feature-coverage.json');
const snapshot = await json('website/public/data/roadmap.json');
const rows = new Map(snapshot.items.map(item => [item.id, item]));

test('coverage IDs, evidence and Core tracking mappings are complete', async () => {
  assert.match(audit.reference_version, /^\d+\.\d+\.\d+$/);
  assert.match(audit.audit_source, /^https:\/\/github\.com\/aydinuzmez\/DynaMo2D\/blob\/[a-f0-9]{40}\//);
  assert.equal(professionalCoverage(audit.requirements).total, 86);
  assert.equal(new Set(audit.requirements.map(row => row.id)).size, audit.requirements.length);
  for (const row of audit.requirements) {
    assert.match(row.id, /^PRO-\d{3}$/);
    for (const field of ['requirement', 'equivalent', 'acceptance', 'gap', 'platform'])
      assert.ok(row[field], row.id + ' missing ' + field);
    assert.ok(['Implemented', 'Partial', 'Missing', 'Not Applicable'].includes(row.implementation));
    assert.ok(['PASS', 'PARTIAL', 'NOT VERIFIED'].includes(row.verification));
    if (row.verification === 'PASS') {
      assert.equal(row.implementation, 'Implemented');
      assert.ok(row.test_evidence.length, row.id);
    }
    if (row.implementation === 'Not Applicable') {
      assert.ok(row.applicability_reason && row.release === 'Outside benchmark');
    } else if (row.id === 'PRO-071') {
      assert.equal(row.release, 'v1.1');
    } else {
      assert.equal(row.release, 'Core v1.0');
      assert.ok(row.roadmap_ids.some(id => rows.get(id)?.scope === 'Core'), row.id);
    }
    for (const id of [...row.roadmap_ids, ...row.dependencies]) assert.ok(rows.has(id), id);
    for (const path of [...row.implementation_evidence, ...row.test_evidence])
      await access(new URL(path.split('#')[0], root));
  }
  for (const item of rows.values()) {
    if (!item.id.startsWith('DYN-PRO-COVER-')) continue;
    assert.equal(item.release, 'v1.0');
    assert.equal(item.release_blocker, 'Yes');
    assert.ok(audit.requirements.some(row => row.roadmap_ids.includes(item.id)));
  }
});

test('a cross-phase functional gap blocks 100% without changing historical phase counts', () => {
  const core = {scope: 'Core', release: 'v1.0', workflow: 'Done', verification: 'PASS'};
  const items = [
    {...core, id: 'phase', kind: 'phase'},
    {...core, id: 'package', kind: 'task', parent: 'phase', release_blocker: 'Yes'},
    {...core, id: 'gate', kind: 'gate', release_blocker: 'Yes'},
  ];
  const excluded = {release: 'Outside benchmark', implementation: 'Not Applicable', verification: 'NOT VERIFIED'};
  const ready = {release: 'Core v1.0', implementation: 'Implemented', verification: 'PASS', platform: 'macOS ARM64', test_evidence: ['test']};
  const partial = {release: 'Core v1.0', implementation: 'Partial', verification: 'PARTIAL'};
  const incomplete = professionalCoverage([ready, partial, excluded]);
  assert.deepEqual(incomplete, {total: 2, verified: 1, pending: 1, missing: 0, percentage: 50, implemented: 1, partial: 1, notApplicable: 1});
  assert.deepEqual(phaseProgress(items, incomplete),
    {completed: 1, total: 1, active: [], awaitingReleaseGates: true, percentage: 99});
  assert.equal(phaseProgress(items, professionalCoverage([ready, excluded])).percentage, 100);
});


test('release readiness requires independent gates and evidence for coverage', () => {
  const claim = {release: 'Core v1.0', implementation: 'Implemented', verification: 'PASS'};
  assert.equal(professionalCoverage([claim]).verified, 0);
  const coverage = professionalCoverage([{...claim, platform: 'macOS', test_evidence: ['native test']}]);
  const gates = [{id: 'coverage', source: 'requirements'}, {id: 'metal', verification: 'NOT VERIFIED'}];
  assert.equal(coverage.percentage, 100);
  assert.equal(releaseReadiness([], coverage, gates).ready, false);
  const macReady = [gates[0], {...gates[1], verification: 'PASS'}];
  const windows = {id: 'd3d12', release: 'v1.1', verification: 'NOT VERIFIED'};
  assert.deepEqual(releaseReadiness([], coverage, [...macReady, windows]), {gates: [
    {...gates[0], verification: 'PASS'}, macReady[1],
  ], ready: true});
});


test('mandatory release gate definitions are complete and traceable', async () => {
  const gates = await json('docs/development/release-gates.json');
  assert.equal(new Set(gates.map(gate => gate.id)).size, gates.length);
  assert.deepEqual(gates.flatMap(gate => gate.source ?? []), ['requirements', 'engineering']);
  for (const gate of gates.filter(gate => !gate.source)) {
    assert.ok(['PASS', 'PARTIAL', 'NOT VERIFIED', 'FAIL'].includes(gate.verification));
    assert.ok(gate.roadmap_ids.length && gate.roadmap_ids.every(id => rows.has(id)), gate.id);
    if (gate.release === 'v1.1') {
      for (const id of gate.roadmap_ids) {
        assert.equal(rows.get(id).release, 'v1.1', id);
        assert.equal(rows.get(id).scope, 'Future', id);
      }
    }
    if (gate.verification === 'PASS') {
      assert.ok(gate.evidence?.length && gate.platform, gate.id);
      for (const path of gate.evidence) await access(new URL(path.split('#')[0], root));
    }
  }
});
