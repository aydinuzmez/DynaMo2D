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
