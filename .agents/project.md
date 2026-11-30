# truelymostwanted-godot-engine · truely-godot-agentic

Resume reads only `## Parameters` + newest `.agents/reports/Report-*.md`. History: `.agents/state/history.md`. Values `KEY='value'`, no `;`; fixed (not stored): de/en, 100 steps, 85 %, 5 min.
## Parameters
```ini
MODE='Resume'
PROFILE='engine'
REPO_PARAMETER='TruelyMostWanted/truelymostwanted-godot-engine'
APPROVAL='Autonomous'
MAX_ISSUE_AGENTS='3'
USE_CAVEMAN='true'
```
## Derived
```ini
PROJECT_NAME='truelymostwanted-godot-engine'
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
BUILD_COMMAND='powershell.exe -NoProfile -ExecutionPolicy Bypass -File truely/build.ps1 module_mono_enabled=yes tests=yes accesskit=no d3d12=no -k'
BUILD_GREP='error C|error LNK|warning C'
BUILD_LOCK='P:/scons-cache/truely-build.lock'
GLUE_COMMAND='bin/godot.windows.editor.x86_64.mono.console.exe --headless --generate-mono-glue modules/mono/glue'
ASSEMBLIES_COMMAND='python modules/mono/build_scripts/build_assemblies.py --godot-output-dir=./bin --godot-platform=windows --push-nupkgs-local P:/Projects/GitHub/nuget-local && rm -rf ~/.nuget/packages/godotsharp/4.8.0-* ~/.nuget/packages/godotsharpeditor/4.8.0-* ~/.nuget/packages/godot.net.sdk/4.8.0-* ~/.nuget/packages/godot.sourcegenerators/4.8.0-*'
TEST_COMMAND='timeout 1500 bin/godot.windows.editor.x86_64.mono.console.exe --headless --test'
DOCTOOL_COMMAND='bin/godot.windows.editor.x86_64.mono.console.exe --doctool --headless'
DOCTOOL_PATHS='doc modules'
LINT_COMMAND='python <skill>/scripts/integrate/lint-diff.py --base origin/truely-godot-engine --repo <worktree> --profile engine'
CHECK_COMMAND='cd <testproject> && powershell.exe -NoProfile -ExecutionPolicy Bypass -File godot-project/checks/run-checks.ps1 -Godot <worktree>/bin/godot.windows.editor.x86_64.mono.console.exe -Feature <feature>'
PLAYTEST_COMMAND='powershell.exe -NoProfile -ExecutionPolicy Bypass -File P:/wt/pt/p022/run.ps1 -Scenario pt_<feature> -Exe <worktree>/bin/godot.windows.editor.x86_64.mono.console.exe -TimeoutSec 180'
PROCESS_PATTERN='scons*|godot*|cl.exe|link.exe'
```
## State
```ini
LAST_INTEGRATED_COMMIT='ff94a83914'
UPDATED='2026-11-30'
```
- Merged 2026-11-30: #488 #478 #530 #479 #527 #346 #533 #526 #497 #531.
- Running: #481 (+#466) on branch `481-feature-data-docks-on-data-grid`, draft PR #545, waves 1+2 pushed (383a708100), wave 3a (Data Tree + schema picker) running, wave 3b (#466 polish, docs, wiki, review) next.
- Next after #481: #528, #534, #537, #540; outside the chain #487, #512.
- Open for owner: manual check #479 (drops), `choco upgrade opencode` (free tier needs ≥1.18.0).

## Rules
- 2026-11-23: branch `<nn>-<type>-<name>` from `truely-godot-engine`, squash merge after local green, feature branches never deleted; full CI only on `truely-godot-engine-releases` (2026-11-26, #273).
- 2026-11-23: wiki mandatory per issue (guide + class pages, numbered TOC). 2026-11-24: meaningful names, enums/typed options, no type suffix.
- 2026-11-27: changes to a merged feature: comment + reopen its issue, fix on its branch, squash again. Measurements in issue AND PR AND wiki bottom `## Measurements`.
- 2026-11-28: every CI failure becomes a rule in `truely/PIPELINE-CONVENTIONS.md` and, if lint-able, in `pipeline_lint.py`.
- 2026-11-29: ask the owner before data models, API and UI; max 3 agents; merged = teardown worktrees at once (branches stay); test-project worktrees from `origin/main`.
- 2026-11-30: own features may break (no aliases), Godot APIs additive only. Comments max ~20 lines; log every fix/regression/perf/follow-up in tracker #470 with links.
- 2026-11-30: playtests: own scenario, `--check-only` first, `run.ps1 -Fresh`, never edit `plugin.gd`, one retry, never without `bin/GodotSharp`.
- 2026-11-30: models: Opus only core API/decisions, Sonnet features, Haiku docs/inventory/test project/wiki/diff review; OpenCode free models for prepared text jobs (public content only).
- Releases: `Truely_Godot<ver>-<status>_<hash>_<platform>`, public pre-release after green CI, curated notes by topic, one entry per feature. Wiki how-tos short, code via `<!-- embed: path#Lx-Ly -->`.
