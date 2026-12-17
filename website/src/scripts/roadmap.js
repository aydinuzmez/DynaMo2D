import { activePhaseProgress, phaseProgress } from '../lib/phase-progress.mjs';

const container = document.querySelector('#roadmap');
const results = document.querySelector('#results');
const message = document.querySelector('#result-count');
const search = document.querySelector('#find-task');
const selectors = [...container.querySelectorAll('select')];
const buttons = [...container.querySelectorAll('.view-switch button')];
const PAGE = 18;
const coverageIds = new Set((container.dataset.coverageIds || '').split(' '));

const audit = document.querySelector('#feature-audit');
const auditRows = [...document.querySelectorAll('.audit-row')];
const auditByWork = new Map();
const auditSearchText = new Map();
const query = new URLSearchParams(location.search);
const normalize = value => value.trim().replace(/\s+/g, ' ').toLowerCase();

for (const row of auditRows) {
  auditSearchText.set(row, normalize(row.textContent));
  for (const id of row.dataset.work.split(' ').filter(Boolean)) {
    if (!auditByWork.has(id)) auditByWork.set(id, []);
    auditByWork.get(id).push(row);
  }
}

if (audit) {
  const searchField = document.querySelector('#find-requirement');
  const area = document.querySelector('#audit-area');
  const verification = document.querySelector('#audit-verification');
  const count = document.querySelector('#audit-count');

  function filterAudit() {
    const term = normalize(searchField.value);
    let visible = 0;
    for (const row of auditRows) {
      row.hidden = (area.value !== '' && row.dataset.area !== area.value) ||
        (verification.value !== '' && row.dataset.verification !== verification.value) ||
        !auditSearchText.get(row).includes(term);
      if (!row.hidden) visible++;
    }
    count.textContent = visible ? visible + ' matching requirements' : 'No matching requirements. Try clearing a filter.';
  }

  function openAnchor() {
    const target = document.getElementById(location.hash.slice(1));
    if (!target) return;
    if (target.id === 'full-audit') {
      audit.open = true;
      audit.querySelector(':scope > summary').focus({preventScroll: true});
      return;
    }
    if (target.matches('.audit-row') && target.hidden) {
      searchField.value = area.value = verification.value = '';
      filterAudit();
    }
    const disclosures = [];
    for (let node = target; node; node = node.parentElement) {
      if (node.matches('details')) disclosures.push(node);
    }
    for (const disclosure of disclosures.reverse()) disclosure.open = true;
    if (disclosures.length) {
      const summary = target.querySelector(':scope > summary');
      summary?.focus({preventScroll: true});
      target.scrollIntoView?.({block: 'start'});
    }
  }

  document.querySelector('#audit-filters').hidden = false;
  if ([...area.options].some(option => option.value === query.get('area'))) area.value = query.get('area');
  searchField.addEventListener('input', filterAudit);
  area.addEventListener('change', filterAudit);
  verification.addEventListener('change', filterAudit);
  window.addEventListener('hashchange', openAnchor);
  filterAudit();
  // On a direct page load, let the browser finish its initial fragment navigation first.
  if (document.readyState === 'complete') openAnchor();
  else window.addEventListener('load', openAnchor, {once: true});
}

function element(tag, label, className) {
  const node = document.createElement(tag);
  if (label != null) node.textContent = label;
  if (className) node.className = className;
  return node;
}
function link(label, href) {
  const node = element('a', label);
  if (href.startsWith('https://github.com/aydinuzmez/DynaMo2D/')) node.href = href;
  return node;
}
function updateReadout(data) {
  document.querySelector('#freshness').textContent =
    'Snapshot updated ' + new Date(data.generated_at).toLocaleString(undefined, { timeZone: 'UTC' }) + ' UTC';
  const progress = document.querySelector('#progress');
  const kinds = [['phase','Phases'],['milestone','Milestones'],['task','Tasks'],['subtask','Subtasks']];
  const rows = data.items;
  for (const [kind, name] of kinds) {
    const members = rows.filter(row => row.kind === kind);
    // Milestone anchors have no independent workflow field. Derive completion from child tasks.
    const done = members.filter(row => row.workflow === 'Done' || kind === 'milestone' &&
      rows.some(child => child.parent === row.id) &&
      rows.filter(child => child.parent === row.id).every(child => child.workflow === 'Done'));
    const panel = element('div', name, 'panel');
    panel.append(element('strong', done.length + ' / ' + members.length + ' done'));
    progress.append(panel);
  }
  const release = phaseProgress(rows);
  for (const [scope, label] of [['Future', 'Future Features'], ['R&D', 'Research & Development']]) {
    const work = rows.filter(row => row.scope === scope && ['task', 'subtask'].includes(row.kind));
    const done = work.filter(row => row.workflow === 'Done' && row.verification === 'PASS');
    const panel = element('div', label, 'panel');
    panel.append(element('strong', done.length + ' / ' + work.length + ' verified'));
    progress.append(panel);
  }
  for (const phase of release.active) {
    const historical = activePhaseProgress(rows, phase);
    const panel = element('div', phase.title + ' · full phase', 'panel');
    panel.append(element('strong', historical.percentage + '% ' + historical.label.toLowerCase()));
    progress.append(panel);
  }
}

function start(data) {
  const rows = data.items;
  const index = new Map(rows.map(row => [row.id, row]));
  const children = new Map();
  for (const row of rows) {
    if (!children.has(row.parent)) children.set(row.parent, []);
    children.get(row.parent).push(row);
    row.searchText = [row.title,row.id,row.summary,row.category,row.scope,...row.requirements,...(row.core_requirements || [])].filter(Boolean).join(' ').toLowerCase();
  }
  for (const select of selectors) {
    const key = select.dataset.filter;
    if (key === 'scope') continue;
    const values = key === 'workflow' ? data.workflows : key === 'verification' ? data.verifications :
      [...new Set(rows.map(row => row[key]).filter(Boolean))].sort();
    select.append(...values.map(value => new Option(value, value)));
  }
  buttons.find(button => button.value === 'timeline').hidden = !rows.some(row => row.due);
  let view = 'tree';
  let term = '';
  let retained = new Set();
  let filtering = false;
  const expanded = new Set();
  const jump = query.get('task');
  if (jump && index.has(jump)) {
    for (let row = index.get(jump); row; row = index.get(row.parent)) expanded.add(row.id);
  }

  function detail(row) {
    const body = element('div', null, 'contents');
    const meta = [row.id,row.category,row.priority,row.scope,row.feature_priority,row.release,
      row.release_blocker === 'Yes' ? 'Release blocker' : null,row.platform,row.verification_scope].filter(Boolean);
    if (row.phase) meta.splice(1, 0, 'Phase ' + row.phase);
    if (row.milestone_key && index.has(row.milestone_key)) meta.push(index.get(row.milestone_key).title);
    body.append(element('p', meta.join(' · '), 'meta'));
    if (row.due) body.append(element('p', 'Scheduled milestone · ' + row.due.slice(0,10)));
    if (row.summary) body.append(element('p', row.summary));
    const linkedAudit = auditByWork.get(row.id) || [];
    const criteria = new Set(linkedAudit.map(item => normalize(item.querySelector('[data-acceptance] span').textContent)));
    for (const [label, entries] of [
      ['Core release requirements', row.core_requirements || []],
      [row.core_requirements?.length ? 'Original acceptance criteria' : 'Acceptance criteria', row.requirements],
    ]) {
      const list = element('ul');
      for (const entry of entries) {
        const key = normalize(entry);
        if (criteria.has(key)) continue;
        criteria.add(key);
        list.append(element('li', entry));
      }
      if (list.children.length) body.append(element('strong', label), list);
    }
    if (linkedAudit.length) {
      const list = element('ul');
      for (const entry of linkedAudit) {
        const item = element('li');
        const anchor = element('a', entry.querySelector('summary').textContent.trim());
        anchor.href = '#' + entry.id;
        item.append(anchor);
        list.append(item);
      }
      body.append(element('strong', 'Related Core audit records'), list);
    }
    for (const [platform, verdict] of Object.entries(row.platform_evidence)) body.append(element('p', platform + ' · ' + verdict));
    const related = [['Parent', row.parent ? [row.parent] : []], ['Depends on', row.depends_on],
                     ['Subtasks', (children.get(row.id) || []).filter(item=>item.kind==='subtask').map(item=>item.id)]];
    for (const [name, ids] of related) {
      if (!ids.length) continue;
      const line = element('p', name + ' ');
      for (const id of ids) {
        const target = index.get(id);
        if (target) line.append(link(target.title + ' (' + (target.workflow || 'No workflow') + ')', target.issue), ' · ');
      }
      body.append(line);
    }
    const blockers = element('ul');
    for (const href of row.public_blockers || []) {
      const issue = /^https:\/\/github\.com\/([A-Za-z0-9_.-]+\/[A-Za-z0-9_.-]+)\/issues\/([1-9][0-9]*)$/.exec(href);
      if (!issue) continue;
      const item = element('li');
      const blocker = element('a', issue[1] + ' #' + issue[2]);
      blocker.href = href;
      item.append(blocker);
      blockers.append(item);
    }
    if (blockers.children.length) body.append(element('strong', 'Blocking issues outside the roadmap'), blockers);
    const evidence = element('p', null, 'meta');
    evidence.append(link('GitHub issue', row.issue));
    row.evidence.forEach((href, i) => evidence.append(link('Evidence ' + (i + 1), href)));
    body.append(evidence, element('p', 'Issue updated ' + row.updated.slice(0,10), 'caption'));
    return body;
  }

  function record(row, hierarchical) {
    const disclosure = element('details', null, hierarchical ? 'branch' : 'card');
    disclosure.dataset.row = row.id;
    const summary = element('summary', row.title + ' ');
    summary.append(element('small', [row.workflow,row.verification].filter(Boolean).join(' · ')));
    disclosure.append(summary);
    const fill = () => {
      if (disclosure.children.length > 1) return;
      const body = detail(row);
      if (hierarchical) {
        for (const child of children.get(row.id) || []) {
          if (!filtering || retained.has(child.id)) body.append(record(child, true));
        }
      }
      disclosure.append(body);
    };
    disclosure.addEventListener('toggle', () => {
      if (disclosure.open) { expanded.add(row.id); fill(); } else expanded.delete(row.id);
    });
    if (expanded.has(row.id) || filtering && hierarchical && (children.get(row.id) || []).some(child => retained.has(child.id))) {
      disclosure.open = true;
      fill();
    }
    return disclosure;
  }

  function paginated(parent, records) {
    let offset = 0;
    const more = element('button', 'Show more');
    more.type = 'button';
    const next = () => {
      const slice = records.slice(offset, offset + PAGE);
      const cards = slice.map(row => record(row, false));
      more.before(...cards);
      offset += slice.length;
      more.hidden = offset >= records.length;
      return cards;
    };
    parent.append(more);
    more.addEventListener('click', () => next()[0]?.querySelector('summary')?.focus());
    next();
  }

  function render() {
    term = search.value.trim().toLowerCase();
    filtering = term.length > 0 || selectors.some(select => select.value);
    const visible = rows.filter(row => (!term || row.searchText.includes(term)) &&
      selectors.every(select => {
        if (!select.value) return true;
        if (select.dataset.filter === 'scope' && select.value === 'professional') return coverageIds.has(row.id);
        if (select.dataset.filter === 'scope' && select.value === 'Core') return row.scope === 'Core' && row.release === 'v1.0';
        return row[select.dataset.filter] === select.value;
      }));
    retained = new Set();
    for (const match of visible) {
      for (let row = match; row && !retained.has(row.id); row = index.get(row.parent)) retained.add(row.id);
    }
    results.replaceChildren();
    message.textContent = visible.length
      ? visible.length + ' matching records' : 'No matching records. Try a broader search or clear a filter.';
    if (!visible.length) return;
    if (view === 'tree') {
      results.className = 'list';
      results.append(...(children.get(null) || []).filter(row => retained.has(row.id)).map(row => record(row,true)));
    } else if (view === 'board') {
      results.className = 'board';
      const tasks = visible.filter(row => row.kind === 'task' || row.kind === 'subtask');
      for (const state of data.workflows) {
        const lane = element('section', null, 'lane');
        const matching = tasks.filter(row => row.workflow === state);
        lane.append(element('h3', state + ' · ' + matching.length));
        paginated(lane, matching);
        results.append(lane);
      }
    } else {
      results.className = 'list';
      const listed = view === 'timeline' ? visible.filter(row => row.due).sort((a,b) => a.due.localeCompare(b.due)) : visible;
      paginated(results, listed);
    }
  }
  updateReadout(data);
  selectors.forEach(select => select.addEventListener('change', render));
  let update;
  search.addEventListener('input', () => { clearTimeout(update); update = setTimeout(render, 90); });
  buttons.forEach(button => button.addEventListener('click', () => {
    view = button.value;
    buttons.forEach(item => item.setAttribute('aria-pressed', String(item === button)));
    render();
  }));
  render();
  if (jump && index.has(jump)) {
    const inventory = container.closest('details');
    if (inventory) inventory.open = true;
    const target = results.querySelector('[data-row="' + CSS.escape(jump) + '"] summary');
    target?.focus();
  }
}

fetch(container.dataset.source).then(async response => {
  if (!response.ok) throw new Error('Snapshot request failed');
  const data = await response.json();
  if (data.schema_version !== 1 || !Array.isArray(data.items)) throw new Error('Unsupported snapshot');
  start(data);
}).catch(() => {
  message.textContent = 'The snapshot is unavailable. Open the GitHub Project to browse tasks.';
});
