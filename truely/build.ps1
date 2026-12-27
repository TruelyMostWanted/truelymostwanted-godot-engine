<#
.SYNOPSIS
    Builds our own engine version (editor or export templates) with SCons.

.DESCRIPTION
    Marks the build as our own version without changing version.py
    (so the upstream sync causes no conflicts):
      BUILD_NAME           -> e.g. "v4.7.dev.truely.<hash>"
      GODOT_VERSION_STATUS -> status of the Godot base, e.g. "beta5"; without -Status it is read from truely/godot-status.txt
      TRUELY_STAGE         -> stage the engine shows, e.g. "Dev11"; without -Stage the one of the newest run on GitHub

    Additional SCons options are simply appended, e.g. module_mono_enabled=yes.
    You can put permanent local options in custom.py in the repo root (it is in .gitignore).

.EXAMPLE
    ./truely/build.ps1                                  # Editor, Windows
    ./truely/build.ps1 -Target template_release         # Export-Template
    ./truely/build.ps1 -Status beta5 module_mono_enabled=yes
#>
[CmdletBinding(PositionalBinding = $false)]
param(
    [ValidateSet('editor', 'template_debug', 'template_release')]
    [string]$Target = 'editor',
    [string]$Platform = 'windows',
    [string]$BuildName = 'truely',
    [string]$Status = '',
    [string]$Stage = '',
    [Parameter(ValueFromRemainingArguments = $true)]
    [string[]]$SconsArgs
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
Push-Location $root
try {
    $env:BUILD_NAME = $BuildName
    # Without -Status the status of the Godot base comes from truely/godot-status.txt (e.g. "beta5").
    $statusFile = Join-Path $PSScriptRoot 'godot-status.txt'
    if (-not $Status -and (Test-Path $statusFile)) { $Status = (Get-Content $statusFile -TotalCount 1).Trim() }
    if ($Status) { $env:GODOT_VERSION_STATUS = $Status } else { Remove-Item Env:GODOT_VERSION_STATUS -ErrorAction SilentlyContinue }

    # Without -Stage a local build is named like the newest development, beta or RC run of this version (#2719).
    # Without a run, `gh` or a connection it has no stage. The commit in the name tells the builds apart.
    if (-not $Stage -and (Get-Command gh -ErrorAction SilentlyContinue)) {
        $version = (Get-Content (Join-Path $PSScriptRoot 'version.txt') -TotalCount 1).Trim()
        $pattern = "^Truely$([regex]::Escape($version))-(?:(Dev[1-9]\d*)\b|Release(?:DryRun)? \(((?:Beta|RC)[1-9]\d*)\b)"
        try {
            $names = gh api 'repos/TruelyMostWanted/truelymostwanted-godot-engine/actions/runs?event=workflow_dispatch&per_page=100' --jq '.workflow_runs[].display_title' 2>$null
            foreach ($name in $names) {
                if ($name -cmatch $pattern) { $Stage = if ($Matches[1]) { $Matches[1] } else { $Matches[2] }; break }
            }
        } catch { Write-Host '==> no stage: GitHub gave no answer' }
    }
    if ($Stage) { $env:TRUELY_STAGE = $Stage } else { Remove-Item Env:TRUELY_STAGE -ErrorAction SilentlyContinue }

    # Shared SCons cache for all working trees (git worktrees of agents reuse the objects).
    # Set TRUELY_SCONS_CACHE once per machine, e.g. setx TRUELY_SCONS_CACHE P:\scons-cache
    $hasCache = @($SconsArgs | Where-Object { $_ -like 'cache_path=*' }).Count -gt 0
    if ($env:TRUELY_SCONS_CACHE -and -not $hasCache) {
        $limit = if ($env:TRUELY_SCONS_CACHE_LIMIT) { $env:TRUELY_SCONS_CACHE_LIMIT } else { '40' }
        $SconsArgs = @($SconsArgs) + @("cache_path=$($env:TRUELY_SCONS_CACHE)", "cache_limit=$limit")
    }
    $jobs = [Environment]::ProcessorCount
    Write-Host "==> scons platform=$Platform target=$Target (BUILD_NAME=$BuildName, status=$Status, stage=$Stage) $SconsArgs" -ForegroundColor Cyan
    & scons "platform=$Platform" "target=$Target" "-j$jobs" @SconsArgs
    exit $LASTEXITCODE
} finally {
    Pop-Location
}
