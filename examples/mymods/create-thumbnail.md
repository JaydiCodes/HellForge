# Thumbnail and icon rendering

<!-- diataxis: how-to -->

Run these commands in PowerShell from the repository root. Each mod has its own `thumbnail.html` and `icon.html` beside
its manifest. PNG rendering uses Microsoft Edge on Windows.

## Export game icons

The Jump Pack, UnBalance Pass and Jammer pages use icons from `artifacts\game-icons`. If that folder does not exist,
export icons from your own installation:

```powershell
$cache = '<installation>\mods\hellforge-editor\game-icons.bin'
python scripts\ExportGameIcons.py $cache artifacts\game-icons
```

Keep the exported icons on your PC; do not share or commit them. Spend My Resources uses its own SVGs, and the Jammer
page also uses an SVG from its mod folder.

## Open the page

```powershell
$html = (Resolve-Path '.\examples\mymods\SpendMyResources\thumbnail.html').Path
Start-Process $html
```

Choose the mod's `thumbnail.html`, save changes, and refresh the browser. The canvas is 1920 by 1080 pixels; smaller
browser windows show scrollbars.

The Jump Pack, Spend My Resources and Jammer thumbnail pages use JavaScript to repeat their background icons.

## Generate the PNG

Close any image editor using the selected mod's `thumbnail.png`, then run:

```powershell
$html = (Resolve-Path '.\examples\mymods\SpendMyResources\thumbnail.html').Path
$png = Join-Path (Split-Path $html) 'thumbnail.png'
$edge = "${env:ProgramFiles(x86)}\Microsoft\Edge\Application\msedge.exe"
$profile = Join-Path $env:TEMP ("HellForge-thumbnail-" + [guid]::NewGuid())
$browserArgs = @(
    '--headless=new'
    '--disable-gpu'
    '--no-first-run'
    '--no-default-browser-check'
    "--user-data-dir=`"$profile`""
    "--screenshot=`"$png`""
    '--window-size=1920,1080'
    '--force-device-scale-factor=1'
    '--hide-scrollbars'
    ([uri]$html).AbsoluteUri
)

try {
    $process = Start-Process -FilePath $edge -ArgumentList $browserArgs -PassThru -Wait
    if ($process.ExitCode -ne 0) {
        throw "Edge failed with exit code $($process.ExitCode)."
    }
    Get-Item -LiteralPath $png
}
finally {
    if (Test-Path -LiteralPath $profile) {
        Remove-Item -LiteralPath $profile -Recurse -Force
    }
}
```

This replaces the selected mod's `thumbnail.png` with a 1920 by 1080 render, without browser controls or scrollbars.
The temporary browser profile keeps rendering separate from your normal Edge session and is removed afterward.

If Edge is installed elsewhere, change `$edge` to its executable path. If you change the canvas dimensions in the CSS,
update `--window-size` to match.

## Generate the mod icon

Open the mod's `icon.html` to edit its background artwork. The pages share `icon.css` for the initials and red border.
Spend My Resources and the Jammer page use their supplied SVGs; the other pages use exported game icons.
The icon pages use JavaScript to tile their artwork in a grid. The Jump Pack icon layers its category and white exports.

Use the PNG command above with these changes:

1. Select the mod's `icon.html` in `$html`.
2. Set `$png` to `Join-Path (Split-Path $html) 'icon.png'`.
3. Change `--window-size=1920,1080` to `--window-size=512,512`.

The resulting `icon.png` is referenced by the mod's manifest and included in its package.
