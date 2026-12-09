param([string]$RewardsPath = (Join-Path $PSScriptRoot '..\examples\mymods\SpendMyResources\src\config\blueprints\kill-rewards.json'))

$ErrorActionPreference = 'Stop'
$rewards = Get-Content -LiteralPath $RewardsPath -Raw -Encoding UTF8 | ConvertFrom-Json
if ($rewards -isnot [System.Management.Automation.PSCustomObject]) {
    throw "Expected a JSON object in '$RewardsPath'."
}

$cataloguePath = Join-Path $PSScriptRoot '..\mappings\entities.json'
$entities = (Get-Content -LiteralPath $cataloguePath -Raw -Encoding UTF8 | ConvertFrom-Json).entities
$enemies = @(
    foreach ($entry in $entities.PSObject.Properties) {
        # Match the hostile roster used by Build-Editor.ps1 for Spend My Resources.
        if ($entry.Value.kind -eq 'enemy' -and $entry.Value.faction -ne 'super_earth') {
            $entry.Value.label
        }
    }
)
if (-not $enemies.Count) {
    throw "No enemies were found in '$cataloguePath'."
}

$listed = [System.Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
foreach ($entry in $rewards.PSObject.Properties) {
    [void]$listed.Add($entry.Name)
}
$missing = [System.Collections.Generic.SortedSet[string]]::new([StringComparer]::Ordinal)
foreach ($name in $enemies) {
    if (-not $listed.Contains($name)) {
        [void]$missing.Add($name)
    }
}
$missing
