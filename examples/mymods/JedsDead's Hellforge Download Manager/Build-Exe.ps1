# Tests the app and compiles it into one EXE that runs on a Windows x64 PC without .NET: bin\HellForgeDownloadManager.exe.
# With -Zip it also makes the ZIP to share, with the player's README and the licences of the included libraries.
#   powershell -ExecutionPolicy Bypass -File Build-Exe.ps1 [-Zip] [-SkipTests]
param([switch]$Zip, [switch]$SkipTests)
$ErrorActionPreference = 'Stop'
$output = Join-Path $PSScriptRoot 'bin'
$exe = Join-Path $output 'HellForgeDownloadManager.exe'

function New-ShareZip {
    $version = ([xml](Get-Content -Raw (Join-Path $PSScriptRoot 'Directory.Build.props'))).SelectSingleNode('//Version').InnerText
    $name = "HellForge Download Manager $version"
    $folder = Join-Path $output $name
    $file = "$folder.zip"
    foreach ($old in $folder, $file) { if (Test-Path $old) { Remove-Item -Recurse -Force $old } }
    Copy-Item -Recurse (Join-Path $PSScriptRoot 'package') $folder
    Copy-Item $exe $folder

    # These libraries carry their licences in the packages that this build used.
    $assets = Get-Content -Raw (Join-Path $PSScriptRoot 'src/App/obj/project.assets.json') | ConvertFrom-Json
    $packages = $assets.project.restore.packagesPath
    $runtime = $assets.project.frameworks.'net10.0'.downloadDependencies | Where-Object name -eq 'Microsoft.NETCore.App.Runtime.win-x64'
    $libraries = @($assets.libraries.PSObject.Properties.Name -match '^(SkiaSharp|HarfBuzzSharp)\.NativeAssets\.Win32/|^Avalonia\.Angle\.Windows\.Natives/')
    $libraries += "$($runtime.name)/$($runtime.version.Trim('[', ']').Split(',')[0])"
    foreach ($library in $libraries) {
        $texts = @(Get-ChildItem (Join-Path $packages $library.ToLowerInvariant()) -File | Where-Object Name -match '^(LICENSE|THIRD-PARTY-NOTICES)')
        if ($texts.Count -eq 0) { throw "No licence was found for $library." }
        foreach ($text in $texts) { Copy-Item $text.FullName (Join-Path $folder "licenses/$($library.Split('/')[0])-$($text.BaseName).txt") }
    }

    # Windows PowerShell's Compress-Archive writes folder names that some unzip programs misread.
    & "$env:SystemRoot\System32\tar.exe" -a -c -f $file -C $output $name
    if ($LASTEXITCODE -ne 0) { throw 'The ZIP could not be made.' }
    Remove-Item -Recurse -Force $folder
    Write-Host ("Ready to share: {0} ({1:N0} MB)" -f $file, ((Get-Item $file).Length / 1MB))
}

if (-not (Get-Command dotnet -ErrorAction SilentlyContinue)) { throw 'Install the .NET 10 SDK first: https://dotnet.microsoft.com/download' }
if (Get-Process HellForgeDownloadManager -ErrorAction SilentlyContinue | Where-Object Path -eq $exe) {
    throw 'Close the Download Manager first: Windows cannot replace an EXE that is running.'
}

if (-not $SkipTests) {
    dotnet run --project (Join-Path $PSScriptRoot 'tests')
    if ($LASTEXITCODE -ne 0) { throw 'The tests failed, so no EXE was made.' }
}
dotnet publish (Join-Path $PSScriptRoot 'src/App') -c Release -r win-x64 -o $output --nologo
if ($LASTEXITCODE -ne 0) { throw 'The EXE could not be made.' }
Write-Host ("Ready: {0} ({1:N0} MB)" -f $exe, ((Get-Item $exe).Length / 1MB))
if ($Zip) { New-ShareZip }
