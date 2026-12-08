# Workspace guidance

Preserve docs and research. Read docs/README.md first. Follow STEP_ZERO lettered
tasks in order; record blocked prerequisites and continue independent work.
Modules 1, 2 and 3 were explicitly authorized on 2026-10-19. Module 3 interaction repairs and Module 4.0a-c workspace UI were authorized on 2026-10-20; Module 4 remaining tasks 4.1a onward were explicitly authorized on 2026-10-20; Module 5 was authorized by the subsequent user reply on 2026-10-20; Module 6 was explicitly authorized on 2026-10-21; Module 7 was explicitly authorized on 2026-10-21 with remaining Module 6 gates left for later; the user subsequently explicitly authorized Modules 8, 9 and 10 in order on 2026-10-22; Modules 11 and 12 were authorized on 2026-11-22 and 2026-11-23. Preserve deferred Blocked gates 6.1b/6.4c/7.4c. No commit or push. Maintain native macOS/Windows/Linux
architecture and the physical 8 GB baseline. Never claim unrun hardware/platform
checks passed. UI owns display meshes; one worker owns exact geometry and writes.
Keep Module 0 experiments under tests; no production feature shortcuts.

Build and evidence commands: cmake/README.md and docs/testing/module-1.md and docs/testing/module-2.md and docs/testing/module-3.md and docs/testing/module-4.md and docs/testing/module-5.md and docs/testing/module-6.md and docs/testing/module-7.md and docs/testing/module-8.md and docs/testing/module-9.md and docs/testing/module-10.md and docs/testing/module-11.md and docs/testing/module-12.md and docs/testing/hosted-ci.md.
Tests must use marked disposable roots and refuse release recovery paths.
Use topic branches and review evidence; no remote/history rewriting without
an actual destination/instruction. Do not delegate automatically.

# graphify
- **graphify** (`~/.agents/skills/graphify/SKILL.md`) - any input to knowledge graph. Trigger: `/graphify`
When the user types `/graphify`, invoke the Skill tool with `skill: "graphify"` before doing anything else.

The user explicitly authorized the T2–T8 core-modeling expansion CM0–CM9 on
2026-10-22. Follow docs/CORE_MODELING.md and the page-indexed coverage register;
implement between Modules 10 and 11. Preserve existing deferred gates; no commit
or push. Milestone status must distinguish experiments,
production implementation, native verification and full acceptance.

On 2026-10-25 the user authorized local commits grouped by feature on separate
review branches. This supersedes the earlier no-commit restriction for those
commits. Do not merge any branch without review; do not push.

On 2026-11-01 the user instructed that each successfully verified module or
lettered module task should be committed and pushed on its separate review
branch. This supersedes the earlier no-push restriction for those completed
changes. Use the configured origin, preserve scoped verification evidence and
blocked acceptance gates, and verify the remote branch after pushing. Do not
merge without review or force-push. This workflow does not authorize starting
additional modules or tasks beyond the user's requested scope.

On 2026-12-08 the user instructed that the earlier "stop before Module 11" be
removed from this file. Modules 11 and 12 are implemented with available-Mac
evidence. On 2026-12-05 the user asked for the project to be completed and
approved merging the review branches into main. Deferred gates 6.1b/6.4c/7.4c
and all unrun Windows/Linux/device checks remain Blocked. PROJECT_STATUS.md holds
the current status.

`.agents/` and `.codex/` are local-only. Never commit them.
