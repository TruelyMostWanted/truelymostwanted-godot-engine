<#
.SYNOPSIS
    Gets the latest state of godotengine/godot and brings it into our own engine.

.DESCRIPTION
    1. fetches origin and upstream
    2. fast-forwards master to upstream/master and pushes it to origin
    3. merges master into truely-godot-engine (only with -MergeIntoEngine)

    master stays a pure copy of upstream. Our own commits belong
    only on truely-godot-engine or on feature branches.

.PARAMETER MergeIntoEngine
    Also merge master into truely-godot-engine. Runs in the worktree where
    truely-godot-engine is checked out (or switches there temporarily).

.PARAMETER Push
    Push the result to origin.

.EXAMPLE
    ./truely/sync-upstream.ps1 -MergeIntoEngine -Push
#>
param(
    [switch]$MergeIntoEngine,
    [switch]$Push
)

$ErrorActionPreference = 'Stop'
$EngineBranch = 'truely-godot-engine'

function Invoke-Git {
    & git @args
    if ($LASTEXITCODE -ne 0) { throw "git $($args -join ' ') failed (exit $LASTEXITCODE)." }
}

Write-Host '==> Fetch origin + upstream' -ForegroundColor Cyan
Invoke-Git fetch --all --prune

# --- fast-forward master to upstream/master -------------------------------
$ahead = [int](git rev-list --count upstream/master..master)
if ($ahead -gt 0) {
    throw "master has $ahead own commits that are not in upstream. master must stay a pure copy of upstream - move the commits to a feature branch."
}

function Get-WorktreeOf([string]$branch) {
    $wt = $null
    foreach ($line in (git worktree list --porcelain)) {
        if ($line -like 'worktree *') { $wt = $line.Substring(9) }
        if ($line -eq "branch refs/heads/$branch") { return $wt }
    }
    return $null
}

$current = git branch --show-current
Write-Host '==> master <- upstream/master (fast-forward)' -ForegroundColor Cyan
$masterDir = Get-WorktreeOf 'master'
if ($masterDir) {
    # master is checked out in a worktree -> fast-forward there.
    Push-Location $masterDir
    try { Invoke-Git merge --ff-only upstream/master } finally { Pop-Location }
} else {
    # Updates the local master without checking it out (fast-forward only).
    Invoke-Git fetch upstream master:master
}
if ($Push) { Invoke-Git push origin master }

if (-not $MergeIntoEngine) {
    Write-Host 'Done. (truely-godot-engine not touched - use -MergeIntoEngine)' -ForegroundColor Green
    return
}

# --- merge master into truely-godot-engine ---------------------------------
$engineDir = Get-WorktreeOf $EngineBranch

$switchedBack = $null
if (-not $engineDir) {
    if (git status --porcelain --untracked-files=no) { throw 'Working directory has changes - please commit or stash first.' }
    $switchedBack = $current
    Invoke-Git switch $EngineBranch
    $engineDir = (Get-Location).Path
}

Push-Location $engineDir
try {
    if (git status --porcelain --untracked-files=no) { throw "Worktree $engineDir has uncommitted changes." }
    Write-Host "==> $EngineBranch <- master  (in $engineDir)" -ForegroundColor Cyan
    & git merge master --no-edit
    if ($LASTEXITCODE -ne 0) {
        Write-Host ''
        Write-Host "Merge conflicts in $engineDir. Resolve them, then 'git add <files>' and 'git commit --no-edit'." -ForegroundColor Yellow
        Write-Host '(rerere is active: conflicts you resolved once are reused automatically next time.)' -ForegroundColor Yellow
        $switchedBack = $null   # do not switch away while the merge is open
        exit 1
    }
    if ($Push) { Invoke-Git push origin $EngineBranch }
} finally {
    Pop-Location
    if ($switchedBack) { Invoke-Git switch $switchedBack }
}

Write-Host 'Done.' -ForegroundColor Green
