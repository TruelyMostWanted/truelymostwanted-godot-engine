# truelymostwanted-godot-engine · truely-godot-agentic

The scripts read this file; agents do not open it. `KEY='value'`, no `;` in values. History: `.agents/state/history.md`.
## Parameters
```ini
PROFILE='engine'
REPO_PARAMETER='TruelyMostWanted/truelymostwanted-godot-engine'
APPROVAL='Autonomous'
MAX_ISSUE_AGENTS='5'
MAX_PLAYTESTS='4'
USE_CAVEMAN='true'
AGENTS='Opus,Sonnet,Haiku'
ROLE_EXECUTION_MODE='AsTasks'
CHAT_LANGUAGE='de'
ISSUE_LANGUAGE='en'
LOAD_MAX_PERCENT='75'
WEEKLY_LIMIT='off'
WEEKLY_STOP_PERCENT='95'
REVIEW_MODE='AllPlaytests'
LOCAL_CI_MODE='Full'
INTEGRATION='Batched'
BATCH_SIZE='6'
CONTEXT_HANDOVER_PERCENT='40'
HUMAN='Person'
```
## Derived
```ini
LOCAL_PATH='P:/Projects/GitHub/truelymostwanted-godot-engine'
BASE_BRANCH='truely-godot-engine'
WORK_DIR='P:/wt'
TEST_PROJECT='P:/Projects/GitHub/godot-custom-build-project'
```
## Platform
```ini
PLATFORM='github'
HOST='github.com'
OWNER='TruelyMostWanted'
REPO='TruelyMostWanted/truelymostwanted-godot-engine'
PROJECT_NUMBER='5'
PROJECT_ID='PVT_kwHOArNCm84Bsymv'
STATUS_FIELD_ID='PVTSSF_lAHOArNCm84Bsymvzhq_C1Q'
OPT_BACKLOG='f26ba37e'
OPT_PLANNING='60aa0e0c'
OPT_NEEDS_BUGFIX='d5b733fb'
OPT_WORK_IN_PROGRESS='c87261e6'
OPT_REVIEW='dba19b8b'
OPT_COMPLETED='2663aaea'
```
## Commands
```ini
BUILD_COMMAND='powershell.exe -NoProfile -ExecutionPolicy Bypass -File truely/build.ps1 module_mono_enabled=yes tests=yes accesskit=no d3d12=no -k -j10'
BUILD_GREP='error C|error LNK|warning C'
BUILD_LOCK='P:/scons-cache/truely-build.lock'
GLUE_COMMAND='bin/godot.windows.editor.x86_64.mono.console.exe --headless --generate-mono-glue modules/mono/glue'
ASSEMBLIES_COMMAND='python modules/mono/build_scripts/build_assemblies.py --godot-output-dir=./bin --godot-platform=windows --push-nupkgs-local P:/Projects/GitHub/nuget-local && rm -rf ~/.nuget/packages/godotsharp/4.8.0* ~/.nuget/packages/godotsharpeditor/4.8.0* ~/.nuget/packages/godot.net.sdk/4.8.0* ~/.nuget/packages/godot.sourcegenerators/4.8.0*'
TEST_COMMAND='timeout 1500 bin/godot.windows.editor.x86_64.mono.console.exe --headless --test'
DOCTOOL_COMMAND='timeout 300 bin/godot.windows.editor.x86_64.mono.console.exe --doctool --headless'
DOCTOOL_PATHS='doc modules'
LINT_COMMAND='python <skill>/scripts/integrate/lint-diff.py --base origin/truely-godot-engine --repo <worktree> --profile engine'
CHECKS_COMMAND='cd <testproject> && powershell.exe -NoProfile -ExecutionPolicy Bypass -File tools/run-checks.ps1 -Godot <worktree>/bin/godot.windows.editor.x86_64.mono.console.exe -Feature <feature>'
PLAYTEST_COMMAND='powershell.exe -NoProfile -ExecutionPolicy Bypass -File P:/wt/pt/p022/run.ps1 -Scenario pt_<feature> -Exe <worktree>/bin/godot.windows.editor.x86_64.mono.console.exe -TimeoutSec 180'
PLAYTEST_REQUIRES='<worktree>/bin/GodotSharp'
# checks always run right after assemblies in the same integrate call (shared local NuGet feed, same version for every worktree)
PROCESS_PATTERN='scons*|godot*|cl.exe|link.exe'
BATCH_CHECKS_COMMAND='cd <testproject> && powershell.exe -NoProfile -ExecutionPolicy Bypass -File tools/run-checks.ps1 -Godot <worktree>/bin/godot.windows.editor.x86_64.mono.console.exe -Changed'
```
## State
```ini
LAST_INTEGRATED_COMMIT='5cd754f4b4'
```
- Notes per issue: P:/wt/issues/<N>/{knowledge.md,wiki/,brief-*.md}; OpenCode research output in .agents/reports/oc-*.md.

## Rules
Only what the skill rules (R1-R51), AGENTS.md and Parameters do not already say. Older wording: `.agents/state/history.md`.
- 2026-12-04: load limit 75 %, 3 agents (skill defaults); GPU load from my games is ignored, RAM and CPU gate; never stop other software.
- Concept + concept review + iteration before every feature; I freeze it.
- 2026-12-09: 0.3.2 feature by feature, one agent at a time, in order (#785, #533, #788, #789, #790); wiki completeness and screenshots first: everything visible without the engine.
- 2026-12-11: a DATAMODEL issue closes when its CODE issue is merged. Benchmarks later: first it works, then it gets fast.
- 2026-12-11: UI playtests: up to 4 playtesters in parallel (MAX_PLAYTESTS=4), windowed editor, each on its own copy of the runner and of the built exe (`P:/wt/pt/bin-<pr>`), so a rebuild never hits a running editor.
- 2026-12-09: every playtest also reads the editor Output tab and Debugger > Errors and classifies each line as relevant or not relevant (brief block `P:/wt/issues/common/playtest-output-tab.md`).
- Own features may break (no aliases); Godot APIs additive only. Tracker: #470.
- Test-project worktrees from `origin/main`.
- Playtests: own scenario, `--check-only` first, `run.ps1 -Fresh`, never edit `plugin.gd`, one retry.
- Upstream-PR concepts stay ignored, except #405 Mask2D. No issues left: new ones from research #601; nothing left: end without successor.
- Releases: `Truely_Godot<ver>-<status>_<hash>_<platform>`, public pre-release after green CI, notes by topic, one entry per feature.
- 2026-12-04: handover at 30 % context (all models). Agents on Opus or lower, no Fable. Features without UI: unit tests + test-project checks replace the scripted playtest.
- 2026-12-04: test project = `guides/` (one sample project) + `unit-tests/<feature>/` (one Godot project per feature), see #695/#696; until merged, new folders go into the old `godot-project/` layout.
- 2026-12-04: feature branches run only their own engine test cases (`--test-case`); the full `--test` suite runs before every release and after every 5th merge (#695 comment).
- 2026-12-04: `wiki/push.sh` must embed-check against a clean `origin/main` worktree of the test project (the local clone is behind and has a local change): use a project.md copy with `TEST_PROJECT` pointing there.
