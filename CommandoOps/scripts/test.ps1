# Builds the test DLL, then runs every harness scenario.
param([switch]$NoBuild)
$root = Split-Path $PSScriptRoot
foreach ($gen in 'make_map.py', 'make_war_map.py') { & python "$root\tools\mapgen\$gen" | Out-Null }
if (-not $NoBuild) { & "$PSScriptRoot\build.ps1" -Test *> "$root\build\build.log"; if (-not $?) { Get-Content "$root\build\build.log" | Select-String error; exit 1 } }
$env:OPS_SEED = '12345'
$bad = 0
foreach ($t in Get-ChildItem "$root\tools\harness\tests\*.txt" | Sort-Object Name) {
    # First line of each scenario: "# args: <harness arguments>"
    $extra = ((Get-Content $t.FullName -TotalCount 1) -replace '^# args:\s*', '') -split '\s+' | Where-Object { $_ }
    $map = 'CommandoOps'										# the test map, unless "@map=Name"
    foreach ($e in $extra) { if ($e -like '@map=*') { $map = $e.Substring(5) } }
    $on = @('-Dir', '../map/', '-Map', $map)
    $extra = @($extra | Where-Object { $_ -ne '@real' -and $_ -notlike '@map=*' })
    $o = pwsh -NoProfile -File "$PSScriptRoot\run.ps1" -Dll ../Release-Test/TiberianDawn.dll @on --script ("../../tools/harness/tests/" + $t.Name) @extra 2>&1
    $ok = $LASTEXITCODE -eq 0
    "{0,-5} {1,-14} {2}" -f $(if ($ok) { 'PASS' } else { 'FAIL' }), $t.BaseName, ($o | Select-Object -Last 1)
    if (-not $ok) { $bad++; $o | Select-String 'expect_.* -> 0|CRASH|FATAL|failed' | ForEach-Object { "      $_" } }
}
exit $bad
