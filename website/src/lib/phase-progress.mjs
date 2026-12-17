const isActive = item => ['In Progress', 'Testing'].includes(item.workflow);
const isCore = item => item.scope === 'Core' && item.release === 'v1.0';
const applicable = item => item.verification !== 'NOT APPLICABLE';
const verified = item => item.workflow === 'Done' && item.verification === 'PASS';

/** Release phase counts use Core obligations; historical verification remains separate. */
export function phaseProgress(items, coverage = null) {
  const phases = items.filter(item => item.kind === 'phase' && isCore(item));
  const byId = new Map(items.map(item => [item.id, item]));
  const blockers = items.filter(item => isCore(item) && item.release_blocker === 'Yes' && applicable(item));
  const completed = phases.filter(phase => {
    const requirements = blockers.filter(item => {
      for (let parent = byId.get(item.parent); parent; parent = byId.get(parent.parent))
        if (parent.id === phase.id) return true;
      return false;
    });
    return requirements.length ? requirements.every(verified) : phase.workflow === 'Done';
  }).length;
  const active = phases.filter(isActive);
  const gates = blockers.filter(item => item.kind === 'gate');
  const releaseRequirements = blockers.filter(item => item.kind !== 'gate');
  const releaseGatesSatisfied = gates.length > 0 && releaseRequirements.length > 0 &&
    gates.every(gate => gate.workflow === 'Done' && !['PARTIAL', 'FAIL', 'NOT VERIFIED'].includes(gate.verification)) &&
    releaseRequirements.every(verified) &&
    (!coverage || coverage.total > 0 && coverage.pending === 0);
  const total = phases.length;
  const percentage = total ? Math.floor(100 * completed / total) : 0;
  const awaitingReleaseGates = percentage === 100 && !releaseGatesSatisfied;

  return {completed, total, active, awaitingReleaseGates,
    percentage: awaitingReleaseGates ? 99 : percentage};
}

/** Include work explicitly marked active, regardless of scope. */
export function currentDevelopment(items) {
  return items.filter(item => ['task', 'subtask'].includes(item.kind) && isActive(item));
}

/** Summarize an active phase's applicable acceptance criteria, or its tracked tasks. */
export function activePhaseProgress(items, phase, coreOnly = false) {
  const children = new Map();
  for (const item of items) {
    if (!children.has(item.parent)) children.set(item.parent, []);
    children.get(item.parent).push(item);
  }
  const tasks = [];
  const pending = [...(children.get(phase.id) ?? [])];
  while (pending.length) {
    const item = pending.pop();
    if (item.kind === 'task' && (!coreOnly || isCore(item))) tasks.push(item);
    if (item.kind === 'milestone') pending.push(...(children.get(item.id) ?? []));
  }

  const criteria = tasks.filter(item => item.id.startsWith(phase.id + '-AC') &&
    /^\d+$/.test(item.id.slice(phase.id.length + 3)) && item.verification !== 'NOT APPLICABLE');

  if (criteria.length) {
    const states = [
      ['Passed', 'passed', 'PASS'],
      ['Partial', 'partial', 'PARTIAL'],
      ['Not verified', 'unverified', 'NOT VERIFIED'],
      ['Failed', 'failed', 'FAIL'],
    ];
    const segments = states.map(([label, style, state]) => ({
      label, style, count: criteria.filter(item => item.verification === state ||
        (state === 'NOT VERIFIED' && !item.verification)).length,
    }));
    const total = criteria.length;
    return {total, segments, label: coreOnly ? 'Core acceptance criteria passed' : 'Acceptance criteria passed',
      percentage: Math.round(1000 * segments[0].count / total) / 10};
  }

  const total = tasks.length;
  const done = tasks.filter(item => coreOnly ? verified(item) : item.workflow === 'Done').length;
  return {
    total, label: coreOnly ? 'Core tasks verified' : 'Tracked tasks done', percentage: total ? Math.floor(100 * done / total) : 0,
    segments: [
      {label: 'Done', style: 'passed', count: done},
      {label: 'Open', style: 'unverified', count: total - done},
    ],
  };
}

/** Audit evidence is independent of the historical phase and issue workflow states. */
export function professionalCoverage(requirements) {
  const applicable = requirements.filter(row => row.release === 'Core v1.0' && row.implementation !== 'Not Applicable');
  const verifiedCount = applicable.filter(row =>
    row.implementation === 'Implemented' && row.verification === 'PASS' &&
    row.test_evidence?.length > 0 && Boolean(row.platform?.trim())).length;
  return {
    total: applicable.length,
    verified: verifiedCount,
    pending: applicable.length - verifiedCount,
    percentage: applicable.length ? Math.floor(1000 * verifiedCount / applicable.length) / 10 : 0,
    implemented: applicable.filter(row => row.implementation === 'Implemented').length,
    partial: applicable.filter(row => row.implementation === 'Partial').length,
    notApplicable: requirements.filter(row => row.implementation === 'Not Applicable').length,
    missing: applicable.filter(row => row.implementation === 'Missing').length,
  };
}

/** Release sign-offs are explicit. Issue closure alone cannot satisfy a gate. */
export function releaseReadiness(items, coverage, definitions) {
  const core = items.filter(item => ['task', 'subtask'].includes(item.kind) &&
    isCore(item) && applicable(item) && item.release_blocker === 'Yes');
  const gates = definitions.filter(gate => (gate.release ?? 'v1.0') === 'v1.0').map(gate => {
    if (gate.source === 'requirements') {
      return {...gate, verification: coverage.total > 0 && coverage.pending === 0 ? 'PASS' : 'PARTIAL'};
    }
    if (gate.source === 'engineering') {
      return {...gate, verification: core.length > 0 && core.every(verified) ? 'PASS' : 'PARTIAL'};
    }
    return gate;
  });
  return {gates, ready: gates.length > 0 && gates.every(gate => gate.verification === 'PASS')};
}
