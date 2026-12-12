# Builds the test DLL, then runs every harness scenario.
param([switch]$NoBuild)
$root = Split-Path $PSScriptRoot
if (-not $NoBuild) { & "$PSScriptRoot\build.ps1" -Test *> "$root\build\build.log"; if (-not $?) { Get-Content "$root\build\build.log" | Select-String error; exit 1 } }
$env:BLOOM_SEED = '12345'
$env:BLOOM_PROFILE = "$root\build\test_profile.ini"		# best scores from test runs never touch the real profile
Remove-Item -Force -EA 0 $env:BLOOM_PROFILE
$bad = 0
foreach ($t in Get-ChildItem "$root\tools\harness\tests\*.txt" | Sort-Object Name) {
    # First line of each scenario: "# args: <harness arguments>"
    $extra = ((Get-Content $t.FullName -TotalCount 1) -replace '^# args:\s*', '') -split '\s+' | Where-Object { $_ }
    # @real in the header runs the scenario on the generated map instead of the stand-in, @fortress on the second map
    $on = if ($extra -contains '@real') { @('-Dir', '../map/', '-Map', 'TiberiumBloom') } else { @('-Map', 'TEST') }
    if ($extra -contains '@fortress') { $on = @('-Dir', '../map/', '-Map', 'TiberiumBloomFortress') }
    $extra = @($extra | Where-Object { $_ -notin '@real', '@fortress' })
    $o = pwsh -NoProfile -File "$PSScriptRoot\run.ps1" -Dll ../Release-Test/TiberianDawn.dll @on --script ("../../tools/harness/tests/" + $t.Name) @extra 2>&1
    $ok = $LASTEXITCODE -eq 0
    "{0,-5} {1,-14} {2}" -f $(if ($ok) { 'PASS' } else { 'FAIL' }), $t.BaseName, ($o | Select-Object -Last 1)
    if (-not $ok) { $bad++; $o | Select-String 'expect_.* -> 0|CRASH|FATAL|failed' | ForEach-Object { "      $_" } }
}
exit $bad
