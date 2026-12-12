param(
    [Parameter(Mandatory=$true)][ValidateSet('act-load','text-stage')][string]$Series,
    [Parameter(Mandatory=$true)][string]$Name,
    [Parameter(Mandatory=$true)][int]$Batch,
    [Parameter(Mandatory=$true)][string]$SourceDir,
    [string]$Generator
)

$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$record = "docs/${Series}-continuation-20260923/BATCH$Batch.md"
$path = Join-Path $repo $record
if (-not (Test-Path -LiteralPath (Join-Path $repo '.git'))) { throw 'Batch handoff requires a Git checkout' }
if (Test-Path -LiteralPath $path) { throw "Batch record already exists: $path" }

& (Join-Path $PSScriptRoot 'build_staged.ps1') -Name $Name -SourceDir $SourceDir -Generator $Generator
$tree = "build-runs/$Name"
$manifest = Get-Content -LiteralPath (Join-Path $repo "$tree/artifacts.json") -Raw -Encoding utf8 | ConvertFrom-Json
$executable = 'kinoko_retdec_rebuild.exe'
$digest = ($manifest.files | Where-Object name -eq $executable).sha256
if (-not $manifest.full_build_succeeded -or -not $manifest.dat_staging_verified -or $digest -notmatch '^[0-9a-f]{64}$') {
    throw "Incomplete build manifest: $tree/artifacts.json"
}
$message = @"
# Batch $Batch - $Name

Source committed before build: $($manifest.source_commit).
Build: $tree.
EXE: runtime-builds/$Name/$executable.
SHA256: $digest.

Quiet Win32 Release configure and full build succeeded, including contract compilation.
Three original DATs were staged beside EXE and size/SHA256 verified.
No game, CTest, contract executable or local automated test was executed.
All earlier artifacts retained. Existing compiler warnings remain.
"@

# Another build may have reserved this batch while compilation was running.
$file = [System.IO.File]::Open($path, [System.IO.FileMode]::CreateNew, [System.IO.FileAccess]::Write)
try {
    $bytes = [System.Text.Encoding]::UTF8.GetBytes($message + [Environment]::NewLine)
    $file.Write($bytes, 0, $bytes.Length)
} finally {
    $file.Dispose()
}
$subject = if ($Series -eq 'act-load') { 'ACT load' } else { 'text/stage' }
git -C $repo add -- $record
if ($LASTEXITCODE -ne 0) { throw "Cannot stage $record" }
git -C $repo commit --only -m "Record $subject batch $Batch quiet build and DAT handoff" -- $record
if ($LASTEXITCODE -ne 0) { throw "Cannot commit $record" }
git -C $repo push
exit $LASTEXITCODE
