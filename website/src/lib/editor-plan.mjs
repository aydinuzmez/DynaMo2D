/** The approved editor layout plan. Status comes from the roadmap snapshot, never from this list. */
const steps = [
  {
    id: 'DYN-P07-AC05-S02', title: 'Menus and search',
    detail: 'Every command has one home. Add objects from the hierarchy, and find anything with search.',
  },
  {
    id: 'DYN-P07-AC05-S03', title: 'Workspace tabs and viewport tools',
    detail: 'Rig, Mesh, Weights and Animate tabs, each with its own labeled tools below the viewport.',
  },
  {
    id: 'DYN-P07-AC05-S04', title: 'Edit in the Inspector',
    detail: 'Change settings directly in the panel instead of opening windows. Slots, bones, constraints, images, skins, slot shapes, characters and most deformer settings are done.',
    // Counted in docs/design/EDITOR_LAYOUT.md. Update both together.
    count: {done: 25, total: 29, label: 'windows replaced'},
  },
  {
    id: 'DYN-P07-AC05-S05', title: 'Animation panel',
    detail: 'A full-width timeline with clips, playback, key tools and options in one place.',
  },
];

const states = {
  Done: ['Done', 'done'],
  Testing: ['Built, final checks open', 'testing'],
  'In Progress': ['In progress', 'active'],
};

export function editorPlan(items) {
  const byId = new Map(items.map(item => [item.id, item]));
  return steps.map(step => {
    const item = step.id ? byId.get(step.id) : undefined;
    const [state, style] = states[item?.workflow] ?? ['Planned', 'planned'];
    return {...step, state, style, issue: item?.issue ?? null};
  });
}
