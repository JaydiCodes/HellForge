# Thumbnail rendering

<!-- diataxis: how-to -->

Run these commands in PowerShell from the repository root. The [thumbnail page](thumbnail.html) needs no server,
dependencies or build step. PNG rendering uses Microsoft Edge on Windows.

## Open the page

```powershell
Start-Process (Resolve-Path '.\examples\mymods\thumbnail.html').Path
```

Edit [thumbnail.html](thumbnail.html), save it, and refresh the browser to see changes. The canvas is 1920 by 1080 pixels;
smaller browser windows show scrollbars.

## Generate the PNG

Close any image editor using [thumbnail.png](thumbnail.png), then run:

```powershell
$html = (Resolve-Path '.\examples\mymods\thumbnail.html').Path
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

This replaces [thumbnail.png](thumbnail.png) with a 1920 by 1080 render, without browser controls or scrollbars.
The temporary browser profile keeps rendering separate from your normal Edge session and is removed afterward.

If Edge is installed elsewhere, change `$edge` to its executable path. If you change the canvas dimensions in the CSS,
update `--window-size` to match.
