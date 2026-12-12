/** Derive the phase completion display from a synchronized roadmap snapshot. */
export function phaseProgress(items) {
  const phases = items.filter(item => item.kind === 'phase');
  const completed = phases.filter(phase => phase.workflow === 'Done').length;
  const active = phases.filter(phase => ['In Progress', 'Testing'].includes(phase.workflow));
  const gates = items.filter(item => item.kind === 'gate');
  const packaging = items.find(item => item.id === 'DYN-P11-PLAN02' && item.kind === 'task');
  const releaseGatesSatisfied = gates.length > 0 && gates.every(gate => gate.workflow === 'Done') &&
    packaging?.workflow === 'Done' && packaging.verification === 'PASS';
  const total = phases.length;
  const percentage = total ? Math.floor(100 * completed / total) : 0;
  const awaitingReleaseGates = percentage === 100 && !releaseGatesSatisfied;

  return {
    completed, total, active, awaitingReleaseGates,
    percentage: awaitingReleaseGates ? 99 : percentage,
  };
}

/** Summarize an active phase's applicable acceptance criteria, or its tracked tasks. */
export function activePhaseProgress(items, phase) {
  const children = new Map();
  for (const item of items) {
    if (!children.has(item.parent)) children.set(item.parent, []);
    children.get(item.parent).push(item);
  }
  const tasks = [];
  const pending = [...(children.get(phase.id) ?? [])];
  while (pending.length) {
    const item = pending.pop();
    if (item.kind === 'task') tasks.push(item);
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
    return {total, segments, label: 'Acceptance criteria passed',
      percentage: Math.round(1000 * segments[0].count / total) / 10};
  }

  const total = tasks.length;
  const done = tasks.filter(item => item.workflow === 'Done').length;
  return {
    total, label: 'Tracked tasks done', percentage: total ? Math.floor(100 * done / total) : 0,
    segments: [
      {label: 'Done', style: 'passed', count: done},
      {label: 'Open', style: 'unverified', count: total - done},
    ],
  };
}
