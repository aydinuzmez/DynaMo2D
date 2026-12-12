# Stage D — Public website verification

DynaMo's static Astro site builds seven routes for GitHub Pages. The roadmap provides hierarchy, Kanban, list, filters, lazy details and GitHub deep links. Timeline is enabled only for snapshots with real milestone dates. The approved logo and favicon are consumed from existing branding assets. No desktop or engine code is affected.

The live export verified 276 GitHub Project records, 14 phases, 30 milestones, 189 tasks, 39 subtasks, 258 child links and six dependencies. Phase 07 remains 13 PASS, 25 PARTIAL and 2 NOT VERIFIED. Snapshot timestamps are export times. No release dates or past implementation dates were inferred from issue creation.

Local schema, DOM and exporter checks passed. They cover malformed inputs, missing data, private text and link rejection, hierarchy, truncated output avoidance, dependency integrity, filter empty state, task deep linking, hostile text and pagination. On this Mac, jsdom initialized the 276-item fixture in approximately 35 ms. A separate synthetic 2,276-item run rendered its initial Kanban cards in approximately 3 ms. These measurements do not include browser layout or network latency. Visual browser viewport and assistive-technology checks remain unverified.

GitHub Actions builds and deploys. Without a dedicated `ROADMAP_READ_TOKEN` Actions secret, the initial site uses the reviewed committed snapshot and scheduled publishing is skipped. The local authenticated live export passed. Pages publication and post-deployment HTTP checks are recorded below after the workflow completes. [Maintenance guide](../../website/README.md)
