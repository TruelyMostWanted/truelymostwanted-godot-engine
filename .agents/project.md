# truelymostwanted-godot-engine · truely-godot-agentic

The scripts read this file; agents do not open it. `KEY='value'`, no `;` in values. History: `.agents/state/history.md`.
## Parameters
```ini
PROFILE='engine'
REPO_PARAMETER='TruelyMostWanted/truelymostwanted-godot-engine'
MAX_ISSUE_AGENTS='15'
MAX_PLAYTESTS='4'
AGENTS='Fable,Opus,Sonnet,Haiku'
CHAT_LANGUAGE='de'
ISSUE_LANGUAGE='en'
LOAD_MAX_PERCENT='80'
GPU_LIMIT_IGNORE='true'
WEEKLY_LIMIT='on'
WEEKLY_STOP_PERCENT='95'
FIVE_HOUR_STOP_PERCENT='90'
LOCAL_CI_MODE='Full'
BATCH_SIZE='5'
CONTEXT_HANDOVER_PERCENT='60'
ORCA_IDE='on'
R46_EMERGENCY_HANDOVER='off'
FEATURE_BATCH_SIZE='5'
WORKFLOW='FullAgentic'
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
OPT_TODO='98f1c512'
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
LAST_INTEGRATED_COMMIT='8270855db97'
TRACKER_ISSUE='895'
```
- Notes per issue: P:/wt/issues/<N>/{knowledge.md,wiki/,brief-*.md}; OpenCode research output in .agents/reports/oc-*.md.

## Rules
Only what the skill rules, AGENTS.md and Parameters do not already say. Older rules: `.agents/state/history.md`.
- 2026-12-23: every feature runs as FullAgentic. I only do APPROVE FEATURE, the AI does the rest. No APPROVE TASKS, REVIEW TASK, REVIEW FEATURE or PATHS issues. The task list stands in `## Tasks` of the FEATURE.
- 2026-12-23: tasks are planned from the approved plan only, short, as few as the size limit allows. Issues removed from a feature also leave its sub-issues.
- A task makes no engine build. One common build for about five features runs all unit tests, the test projects and the playtests in GDScript and C#. Everything green, nothing skipped or loosened.
- Own features may break (no aliases); Godot APIs additive only. Never stop other software, GPU load from my games is ignored.
- Test-project worktrees start from `origin/main`; never work in the checkout of the local clone.
- Playtests: up to 4 at the same time, each on its own copy of the runner and the exe; also read the editor Output tab and Debugger > Errors (`P:/wt/issues/common/playtest-output-tab.md`); own scenario, `--check-only` first, `run.ps1 -Fresh`, never edit `plugin.gd`.
- `wiki/push.sh` checks embeds against a clean `origin/main` worktree of the test project: use a project.md copy with `TEST_PROJECT` pointing there.
- Upstream-PR concepts stay ignored, except #405 Mask2D.
- Releases: `Truely_Godot<ver>-<status>_<hash>_<platform>`, public pre-release after green CI, notes by topic, one entry per feature.
