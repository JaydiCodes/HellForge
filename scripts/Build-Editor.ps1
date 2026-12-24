# Builds HellForge's in-game editor (native/editor, docs/sdk-roadmap.md phase 5a) into artifacts/editor/hellforge-editor, a
# mod folder (manifest, DLL, Dear ImGui's licence) to copy into <installation>/mods. Dear ImGui 1.91.9b (MIT) is fetched
# from GitHub once, pinned by SHA-256, into tools/imgui; it is compiled with the editor by the project's pinned Zig.
# With -Test it also runs native/editor/test/overlay_test.cpp: the editor against a real D3D12 swap chain (then a D3D11 one) in a window of
# its own (shown for a few seconds), with F8, resizes and a screenshot check (then forced into HDR10 and scRGB, the
# colours checked PQ-encoded), and native/editor/test/local_stats_test.cpp,
# its saving into the Local Stats mod.
# Usage: scripts/Build-Editor.ps1 [-Install <installation>] [-Test [-SkipOverlayTest]]   (with -Install, the folder is copied into
# its mods, with the game icons extracted from that installation's game copy; -SkipOverlayTest leaves out overlay_test, which
# needs a GPU and a desktop to draw on, as on CI's hosted runners)
# Usage: scripts/Build-Editor.ps1 -SpendMyResources [-Test]
# Usage: scripts/Build-Editor.ps1 -UnbalancePass [-Test]
# Usage: scripts/Build-Editor.ps1 -JammerOverhaul [-Test]
# Usage: scripts/Build-Editor.ps1 -DebugMenu [-Test]
# Standalone packages include all versioned changelogs beside the manifest.
param([string]$Install,[switch]$Test,[switch]$SkipOverlayTest,[switch]$SpendMyResources,[switch]$UnbalancePass,[switch]$JammerOverhaul,[switch]$DebugMenu)
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
if($SpendMyResources -and ($Install -or $SkipOverlayTest -or $JammerOverhaul)){
    throw '-SpendMyResources builds a standalone mod. Do not combine it with -Install or -SkipOverlayTest.'
}
if($UnbalancePass -and ($SpendMyResources -or $Install -or $SkipOverlayTest -or $JammerOverhaul)){
    throw '-UnbalancePass builds a standalone mod. Do not combine it with -SpendMyResources, -Install or -SkipOverlayTest.'
}
if($JammerOverhaul -and ($Install -or $SkipOverlayTest)){
    throw '-JammerOverhaul builds a standalone mod. Do not combine it with -Install or -SkipOverlayTest.'
}
if($DebugMenu -and ($Install -or $SkipOverlayTest -or $SpendMyResources -or $UnbalancePass -or $JammerOverhaul)){
    throw '-DebugMenu builds a standalone mod. Do not combine it with another build or -Install.'
}
Add-Type -AssemblyName System.IO.Compression.FileSystem
$project=Split-Path -Parent $PSScriptRoot
$buildTools=& (Join-Path $PSScriptRoot 'Get-BuildTools.ps1')
$zig=$buildTools.Zig
$testOut=Join-Path $project 'artifacts/editor/test'
function Test-StandaloneMarkdown([string]$name) {
    return $name -match '^(README|CHANGELOG)(?:[-._].*)?\.md$'
}
function Copy-StandaloneModSources([string]$destination,[string[]]$folders,[switch]$WithoutDevelopment) {
    # A top-level src folder can make HellForge build its own DLL without the overlay.
    $sourceOut=Join-Path $destination 'source'
    if(Test-Path -LiteralPath $sourceOut){Remove-Item -LiteralPath $sourceOut -Recurse -Force}
    New-Item -ItemType Directory $sourceOut|Out-Null
    Copy-Item -LiteralPath $folders -Destination $sourceOut -Recurse
    if($WithoutDevelopment){
        $directories=@(Get-ChildItem -LiteralPath $sourceOut -Directory -Recurse -Force |
            Where-Object {$_.Name -in @('test','tests') -or $_.Name.StartsWith('.')} |
            Sort-Object {$_.FullName.Length} -Descending)
        foreach($directory in $directories){Remove-Item -LiteralPath $directory.FullName -Recurse -Force}
        foreach($file in (Get-ChildItem -LiteralPath $sourceOut -File -Recurse -Force)){
            if($file.Name.StartsWith('.') -or ($file.Extension -ieq '.md' -and -not (Test-StandaloneMarkdown $file.Name))){
                Remove-Item -LiteralPath $file.FullName -Force
            }
        }
    }
}
function Copy-StandaloneModChangelogs([string]$mod,[string]$destination) {
    foreach($file in (Get-ChildItem -LiteralPath $mod -Filter 'CHANGELOG-*.md' -File)){
        Copy-Item -LiteralPath $file.FullName -Destination $destination
    }
}
function Write-UnbalanceArchive([string]$folder,[string[]]$excluded) {
    $manifest=Get-Content -LiteralPath (Join-Path $folder 'hellforge-mod.json') -Raw | ConvertFrom-Json
    $zip=Join-Path (Split-Path -Parent $folder) ('UnbalancePass-'+$manifest.version+'.zip')
    $pending=$zip+'.partial'
    try {
        if(Test-Path -LiteralPath $pending){Remove-Item -LiteralPath $pending}
        [IO.Compression.ZipFile]::CreateFromDirectory($folder,$pending,[IO.Compression.CompressionLevel]::Optimal,$false)
        $package=[IO.Compression.ZipFile]::OpenRead($pending)
        try {
            $leaks=@($package.Entries | Where-Object {$_.Name -in $excluded})
            if($leaks.Count){throw ('UnBalance Pass archive included a stats file: '+$leaks[0].FullName)}
        } finally {
            $package.Dispose()
        }
        Move-Item -LiteralPath $pending -Destination $zip -Force
        Write-Output "Packaged standalone mod: $zip"
    } finally {
        if(Test-Path -LiteralPath $pending){Remove-Item -LiteralPath $pending}
    }
}
function Get-JammerPackageLeaks([string]$folder,[switch]$IgnoreWorkspace) {
    foreach($file in (Get-ChildItem -LiteralPath $folder -File -Recurse -Force)){
        $relative=$file.FullName.Substring($folder.Length+1)
        $parts=$relative -split '[\\/]'
        if($IgnoreWorkspace -and (($parts|Where-Object {$_.StartsWith('.') -or $_.StartsWith('~$')}) -or
            $parts[0] -ceq 'build' -or $relative -match '\.(user|tmp)$')){continue}
        if($relative -match '(^|[\\/])tests?([\\/]|$)' -or
            ($file.Extension -ieq '.md' -and -not (Test-StandaloneMarkdown $file.Name))){$relative}
    }
}
function Test-JammerPackaging {
    $fixture=Join-Path $testOut ('jammer-package-'+[guid]::NewGuid().ToString('N'))
    $fixtureSource=Join-Path $fixture 'input\src'
    $output=Join-Path $fixture 'output'
    try {
        New-Item -ItemType Directory -Force $fixtureSource,(Join-Path $fixtureSource 'tests'),$output|Out-Null
        foreach($name in @('keep.c','README.en.md','CHANGELOG-1.0.0.md','investigation.MD')){
            [IO.File]::WriteAllText((Join-Path $fixtureSource $name),'fixture')
        }
        [IO.File]::WriteAllText((Join-Path $fixtureSource 'tests\fixture.c'),'fixture')
        Copy-StandaloneModSources $output @($fixtureSource) -WithoutDevelopment
        $copied=Join-Path $output 'source\src'
        foreach($name in @('keep.c','README.en.md','CHANGELOG-1.0.0.md')){
            if(-not(Test-Path -LiteralPath (Join-Path $copied $name))){throw "Jammer packaging omitted $name."}
        }
        foreach($name in @('tests\fixture.c','investigation.MD')){
            if(Test-Path -LiteralPath (Join-Path $copied $name)){throw "Jammer packaging included $name."}
        }
        New-Item -ItemType Directory -Force (Join-Path $output 'tests'),(Join-Path $output '.dev')|Out-Null
        [IO.File]::WriteAllText((Join-Path $output 'testing.MD'),'fixture')
        [IO.File]::WriteAllText((Join-Path $output 'tests\fixture.c'),'fixture')
        [IO.File]::WriteAllText((Join-Path $output '.dev\testing.md'),'fixture')
        $all=@(Get-JammerPackageLeaks $output)
        $visible=@(Get-JammerPackageLeaks $output -IgnoreWorkspace)
        if($all.Count -ne 3 -or $visible.Count -ne 2 -or $visible -notcontains 'testing.MD' -or
            $visible -notcontains (Join-Path 'tests' 'fixture.c')){
            throw 'Jammer packaging did not detect stale development files.'
        }
    } finally {
        if(Test-Path -LiteralPath $fixture){Remove-Item -LiteralPath $fixture -Recurse -Force}
    }
}
function Build-OverlayTest {
    $minHook=$buildTools.MinHook
    New-Item -ItemType Directory $testOut -Force|Out-Null
    $hookObjects=@()
    foreach($source in @('src/buffer.c','src/hook.c','src/trampoline.c','src/hde/hde64.c')){
        $object=Join-Path $testOut ('mh_'+[IO.Path]::GetFileNameWithoutExtension($source)+'.o')
        & $zig cc -target x86_64-windows-gnu -O1 -w -I (Join-Path $minHook 'include') -c (Join-Path $minHook $source) -o $object
        if($LASTEXITCODE){throw 'MinHook did not compile.'}
        $hookObjects+=$object
    }
    & $zig c++ -target x86_64-windows-gnu -O1 -std=c++17 -Wall -Werror -Wno-unused-parameter -I (Join-Path $project 'native/mod-sdk') -I (Join-Path $minHook 'include') `
        (Join-Path $project 'native/editor/test/overlay_test.cpp') @hookObjects -ld3d11 -ld3d12 -ldxgi -lgdi32 -o (Join-Path $testOut 'overlay_test.exe')
    if($LASTEXITCODE){throw 'The overlay test did not compile.'}
}
$archive=Join-Path $project 'tools/downloads/imgui-1.91.9b.zip'
$sha='FD37507C8476A6D14CC7C4B352401F31BCBD0F0D995D35390811E968C466F46E'
if(-not(Test-Path -LiteralPath $archive) -or (Get-FileHash -LiteralPath $archive).Hash -ne $sha){
    New-Item -ItemType Directory (Split-Path -Parent $archive) -Force|Out-Null
    Invoke-WebRequest -Uri 'https://github.com/ocornut/imgui/archive/refs/tags/v1.91.9b.zip' -OutFile ($archive+'.partial') -UseBasicParsing
    if((Get-FileHash -LiteralPath ($archive+'.partial')).Hash -ne $sha){Remove-Item -LiteralPath ($archive+'.partial');throw 'Dear ImGui does not match its pinned checksum.'}
    Move-Item -LiteralPath ($archive+'.partial') -Destination $archive -Force
}
$imgui=Join-Path $project 'tools/imgui/imgui-1.91.9b'
$marker=Join-Path $project 'tools/imgui/.hellforge-archive-sha256'
if(-not(Test-Path -LiteralPath $marker) -or [IO.File]::ReadAllText($marker) -ne $sha){
    if(Test-Path -LiteralPath $imgui){Remove-Item -LiteralPath $imgui -Recurse -Force}
    New-Item -ItemType Directory (Join-Path $project 'tools/imgui') -Force|Out-Null
    [IO.Compression.ZipFile]::ExtractToDirectory($archive,(Join-Path $project 'tools/imgui'))
    [IO.File]::WriteAllText($marker,$sha)
}
$out=if($SpendMyResources){Join-Path $project 'artifacts/SpendMyResources'}elseif($UnbalancePass){
    Join-Path $project 'artifacts\UnbalancePass'
}elseif($JammerOverhaul){
    Join-Path $project 'artifacts\JammerOverhaul'
}elseif($DebugMenu){
    Join-Path $project 'artifacts\DebugMenu'
}else{Join-Path $project 'artifacts/editor/hellforge-editor'}
New-Item -ItemType Directory $out -Force|Out-Null
$sources=@('imgui.cpp','imgui_draw.cpp','imgui_tables.cpp','imgui_widgets.cpp','imgui_demo.cpp','backends/imgui_impl_win32.cpp','backends/imgui_impl_dx11.cpp','backends/imgui_impl_dx12.cpp')|ForEach-Object {Join-Path $imgui $_}
$common=@('-target','x86_64-windows-gnu','-O2','-std=c++17','-fno-exceptions','-fno-rtti','-I',(Join-Path $project 'native/mod-sdk'),'-I',$imgui,'-I',(Join-Path $imgui 'backends'),'-DIMGUI_DISABLE_OBSOLETE_FUNCTIONS',('-ffile-prefix-map='+$project+'=.')) # source paths in the DLL are relative: it ships
# Dear ImGui as it is (its own warnings off), then the editor with the warnings every HellForge mod is built with.
$objects=Join-Path $project 'artifacts/editor/obj'
New-Item -ItemType Directory $objects -Force|Out-Null
if($UnbalancePass){
    $balanceMod=Join-Path $project "examples\mymods\JedsDead's Unbalance Pass"
    $generated=Join-Path $objects 'unbalance'
    & dotnet run --project (Join-Path $PSScriptRoot 'JupStats') -v q -- (Join-Path $balanceMod 'hellforge-stats.json') $generated
    if($LASTEXITCODE){throw 'Could not generate the UnBalance Pass live definitions.'}
}
$built=@()
# HDR: ImGui's DX11 and DX12 renderers compile their pixel shader from a fixed string. The editor supplies its own while
# the game draws in HDR (native/editor/editor.cpp, g_hellforgePixelShader), so the one line declaring that string is
# changed in a copy beside the objects; the pinned source stays as it is. A version where the line is not there once stops.
$shaderLine='static const char* pixelShader ='
$shaderHook='extern const char* g_hellforgePixelShader; const char* pixelShader = g_hellforgePixelShader != nullptr ? g_hellforgePixelShader :'
$sources=foreach($source in $sources){
    if([IO.Path]::GetFileName($source) -notin @('imgui_impl_dx11.cpp','imgui_impl_dx12.cpp')){$source;continue}
    $text=[IO.File]::ReadAllText($source)
    if(([regex]::Matches($text,[regex]::Escape($shaderLine))).Count -ne 1){throw ('The HDR shader hook does not fit '+$source+': '+$shaderLine+' is not there once.')}
    $copy=Join-Path $objects ([IO.Path]::GetFileName($source))
    [IO.File]::WriteAllText($copy,$text.Replace($shaderLine,$shaderHook))
    $copy
}
foreach($source in $sources){
    $object=Join-Path $objects ([IO.Path]::GetFileNameWithoutExtension($source)+'.o')
    & $zig c++ @common -w -c $source -o $object
    if($LASTEXITCODE){throw ('Dear ImGui did not compile: '+$source)}
    $built+=$object
}
$shared=Join-Path $project 'examples\mymods\shared-menu'
$sharedSources=@((Join-Path $shared 'menu.cpp'),(Join-Path $shared 'theme.cpp'))
function Build-MenuOverlay([string]$name,[string]$header,[string[]]$includeFolders) {
    $overlay=Join-Path $objects ($name+'-menu-overlay.o')
    $includeArgs=foreach($folder in $includeFolders){'-I';$folder}
    $frontendDefine='-DHF_OVERLAY_FRONTEND=\"'+$header+'\"'
    & $zig c++ @common -Wall -Werror -Wno-unused-parameter -I (Join-Path $project 'native\editor') -I $shared @includeArgs `
        $frontendDefine '-Dhellforge_mod_init=jdmenu_overlay_init' '-DJD_MENU_SHARED' `
        -c (Join-Path $project 'native\editor\editor.cpp') -o $overlay
    if($LASTEXITCODE){throw "The $name shared menu renderer did not compile."}
    return $overlay
}
function Test-SharedMenu {
    $fixtureDir=Join-Path $testOut 'shared-menu'
    New-Item -ItemType Directory $fixtureDir -Force|Out-Null
    $core=@($built|Where-Object {[IO.Path]::GetFileName($_) -notlike 'imgui_impl_*' -and [IO.Path]::GetFileName($_) -ne 'imgui_demo.o'})
    foreach($fixture in @(
        @{define='JD_FAKE_SMR';dll='spend_my_resources.dll'},
        @{define='JD_FAKE_BALANCE';dll='unbalance_pass.dll'},
        @{define='JD_FAKE_JAMMER';dll='jammer_overhaul.dll'},
        @{define='JD_FAKE_DEBUG';dll='debug_menu.dll'})){
        & $zig c++ @common -shared -Wall -Werror -Wno-unused-parameter -I $shared '-DJD_MENU_TEST' ('-D'+$fixture.define) `
            (Join-Path $shared 'menu.cpp') (Join-Path $shared 'test\fixture.cpp') @core -o (Join-Path $fixtureDir $fixture.dll)
        if($LASTEXITCODE){throw "The shared menu $($fixture.define) fixture did not compile."}
    }
    $runner=Join-Path $fixtureDir 'shared_menu_test.exe'
    & $zig c++ @common -Wall -Werror -Wno-unused-parameter (Join-Path $shared 'test\menu_test.cpp') @core -o $runner
    if($LASTEXITCODE){throw 'The shared menu integration test did not compile.'}
    $frontendTest=Join-Path $fixtureDir 'shared_menu_frontend_test.exe'
    $balanceFrontend=Join-Path $project "examples\mymods\JedsDead's Unbalance Pass\overlay"
    & $zig c++ @common -Wall -Werror -Wno-unused-parameter -I $shared -I (Join-Path $project 'native\editor') -I $balanceFrontend `
        (Join-Path $shared 'test\frontend_test.cpp') @sharedSources (Join-Path $project 'native\editor\json.cpp') @core `
        -lgdi32 -o $frontendTest
    if($LASTEXITCODE){throw 'The shared menu frontend fixture did not compile.'}
    & $frontendTest
    if($LASTEXITCODE){throw 'The shared menu frontend fixture failed.'}
    foreach($mask in 1..15){
        foreach($order in @('normal','reverse')){
            & $runner $mask $order
            if($LASTEXITCODE){throw "The shared menu combination $mask ($order) failed."}
        }
    }
    foreach($failed in 0..3){
        & $runner 15 normal $failed
        if($LASTEXITCODE){throw "The shared menu failed-initialization case $failed failed."}
    }
    foreach($kind in 1..2){
        & $runner 15 normal -1 1 $kind
        if($LASTEXITCODE){throw "The incompatible shared menu case $kind failed."}
    }
    foreach($mask in 1..15){
        & $runner $mask normal -1 -1 0 sdk9
        if($LASTEXITCODE){throw "The SDK 9 shared menu combination $mask failed."}
    }
}
if($Test -and ($SpendMyResources -or $UnbalancePass -or $JammerOverhaul -or $DebugMenu)){Test-SharedMenu}
if($DebugMenu){
    $mod=Join-Path $project "examples\mymods\JedsDead's Debug Menu"
    $src=Join-Path $mod 'src'
    $frontend=Join-Path $mod 'overlay'
    $editor=Join-Path $project 'native\editor'
    $sdk=Join-Path $project 'native\mod-sdk'
    $playerLayouts=Join-Path $project 'examples\mymods\SpendMyResources\src'
    $generated=Join-Path $objects 'debug-menu'
    New-Item -ItemType Directory $generated -Force|Out-Null
    $catalogue=Get-Content -LiteralPath (Join-Path $project 'mappings\catalog.json') -Raw -Encoding UTF8 | ConvertFrom-Json
    $references=Get-Content -LiteralPath (Join-Path $project 'mappings\references.json') -Raw -Encoding UTF8 | ConvertFrom-Json
    function Write-DebugList([string]$name,[string[]]$lines) {
        if(-not $lines){throw "No entries were found for $name."}
        [IO.File]::WriteAllLines((Join-Path $generated $name),$lines)
    }
    function Get-DebugText([string]$text) { '"'+$text.Replace('\','\\').Replace('"','\"')+'"' }
    # The catalogue leaves the armory type off its three first items.
    $armoryTypes=@{'AR-23 Liberator'='1';'LAS-16 Sickle'='1';'MG-206 Heavy Machine Gun'='2'}
    $categories=@{'1'='DBG_PRIMARY';'2'='DBG_SUPPORT_WEAPON';'3'='DBG_SIDEARM'}
    Write-DebugList 'debug_weapons.inc' @(foreach($entry in ($catalogue.items.PSObject.Properties | Sort-Object Name)){
        $note=$entry.Value.PSObject.Properties['note']
        $type=if($note -and $note.Value -match '^armory type (\d+)'){$Matches[1]}else{$armoryTypes[$entry.Name]}
        $entity=$catalogue.entities.PSObject.Properties[$entry.Name]
        if(-not $type -or -not $categories.ContainsKey($type) -or -not $entity -or [Convert]::ToUInt32($entry.Value.id,16) -eq 0){continue}
        '    {{{0}, {1}u, UINT64_C({2}), {3}}},' -f $categories[$type],$entry.Value.id,$entity.Value.id,(Get-DebugText $entry.Name)
    })
    Write-DebugList 'debug_stratagems.inc' @(foreach($entry in ($catalogue.stratagems.PSObject.Properties | Sort-Object Name)){
        if($entry.Name -match 'President Reward|Booster'){continue}
        '    {{{0}u, {1}}},' -f $entry.Value.id,(Get-DebugText $entry.Name)
    })
    Write-DebugList 'debug_backpacks.inc' @(foreach($pod in $references.podRacks){
        if($pod.spawnCount -ne 2){continue}
        $weapon,$backpack=@($pod.slots | Select-Object -First 2 | ForEach-Object {$references.pickups.PSObject.Properties[$_.default]})
        if(-not $weapon -or -not $backpack -or $backpack.Value.category -ne 'backpack'){continue}
        '    {{UINT64_C({0}), UINT64_C({1}), UINT64_C({2})}},' -f $weapon.Value.resource,$backpack.Value.resource,$backpack.Value.package
    })
    Write-DebugList 'debug_entities.inc' (@(foreach($entry in $catalogue.entities.PSObject.Properties){
        '    {{UINT64_C({0}), {1}}},' -f $entry.Value.id,(Get-DebugText $entry.Name)
    })+@(foreach($entry in $references.mountedWeapons.PSObject.Properties){
        '    {{UINT64_C({0}), {1}}},' -f $entry.Value.resource,(Get-DebugText $entry.Value.name)
    }))
    Write-DebugList 'debug_projectiles.inc' (@(foreach($entry in $catalogue.projectiles.PSObject.Properties){
        '    {{{0}u, {1}}},' -f $entry.Value.id,(Get-DebugText $entry.Name)
    })+@(foreach($entry in $references.projectiles){
        '    {{{0}u, {1}}},' -f $entry.type,(Get-DebugText $entry.label)
    }))
    $gameplay=Join-Path $objects 'debug_menu.o'
    & $zig cc -target x86_64-windows-gnu -O2 -Wall -Werror -Wno-unused-parameter -I $sdk -I $generated -I $playerLayouts `
        -c (Join-Path $src 'debug_menu.c') -o $gameplay
    if($LASTEXITCODE){throw 'Debug Menu gameplay did not compile.'}
    $dll=Join-Path $out 'debug_menu.dll'
    $overlay=Build-MenuOverlay 'debug' 'frontend.h' @($src,$frontend)
    $renderer=@('icons.cpp','json.cpp','sounds.cpp')|ForEach-Object {Join-Path $editor $_}
    & $zig c++ @common -shared -Wall -Werror -Wno-unused-parameter -s -I $src -I $frontend -I $editor -I $shared `
        '-DJD_MENU_DEBUG' '-DJD_MENU_SHARED' $overlay @renderer @sharedSources `
        (Join-Path $shared 'frontend.cpp') (Join-Path $shared 'entry.cpp') (Join-Path $frontend 'debug_frontend.cpp') $gameplay @built `
        -ld3d11 -ld3d12 -ldxgi -ld3dcompiler_47 -ldwmapi -lgdi32 -lole32 -luser32 -o $dll
    if($LASTEXITCODE){throw 'Debug Menu overlay did not compile.'}
    Get-ChildItem -LiteralPath $out -Filter '*.lib' | Remove-Item
    Copy-Item -LiteralPath (Join-Path $mod 'hellforge-mod.json'),(Join-Path $project 'LICENSE') -Destination $out
    Copy-StandaloneModChangelogs $mod $out
    Copy-Item -LiteralPath (Join-Path $imgui 'LICENSE.txt') -Destination (Join-Path $out 'imgui-LICENSE.txt')
    Copy-StandaloneModSources $out @($src,$frontend,$shared,(Join-Path $playerLayouts 'compat')) -WithoutDevelopment
    Copy-Item -Path (Join-Path $generated '*.inc') -Destination (Join-Path $out 'source\src')
    Write-Output "Built standalone mod: $dll"
    if($Test){
        New-Item -ItemType Directory $testOut -Force|Out-Null
        $gameplayTest=Join-Path $testOut 'debug_menu_test.exe'
        & $zig cc -target x86_64-windows-gnu -O1 -Wall -Werror -Wno-unused-parameter -I $sdk -I $generated -I $playerLayouts `
            (Join-Path $mod 'tests\debug_menu_test.c') -o $gameplayTest
        if($LASTEXITCODE){throw 'The Debug Menu gameplay fixture did not compile.'}
        & $gameplayTest
        if($LASTEXITCODE){throw 'The Debug Menu gameplay fixture failed.'}
        $menuTest=Join-Path $testOut 'debug_menu_page_test.exe'
        $imguiCore=@($built|Where-Object {[IO.Path]::GetFileName($_) -notlike 'imgui_impl_*'})
        & $zig c++ @common -Wall -Werror -Wno-unused-parameter -I $src -I $frontend -I $shared `
            (Join-Path $mod 'tests\menu_test.cpp') (Join-Path $frontend 'debug_frontend.cpp') (Join-Path $shared 'theme.cpp') `
            @imguiCore -o $menuTest
        if($LASTEXITCODE){throw 'The Debug Menu page fixture did not compile.'}
        & $menuTest
        if($LASTEXITCODE){throw 'The Debug Menu page fixture failed.'}
    }
    return
}
if($UnbalancePass){
    $mod=$balanceMod
    $src=Join-Path $mod 'src'
    $frontend=Join-Path $mod 'overlay'
    $editor=Join-Path $project 'native\editor'
    $sdk=Join-Path $project 'native\mod-sdk'
    $gameplay=Join-Path $objects 'unbalance_pass.o'
    & $zig cc -target x86_64-windows-gnu -O2 -Wall -Werror -Wno-unused-parameter -I $sdk -I $generated -DUNBALANCE_OVERLAY `
        -c (Join-Path $src 'unbalance_pass.c') -o $gameplay
    if($LASTEXITCODE){throw 'UnBalance Pass gameplay did not compile.'}
    $dll=Join-Path $out 'unbalance_pass.dll'
    $overlay=Build-MenuOverlay 'balance' 'frontend.h' @($src,$frontend,$generated)
    $renderer=@('icons.cpp','json.cpp','sounds.cpp')|ForEach-Object {Join-Path $editor $_}
    & $zig c++ @common -shared -Wall -Werror -Wno-unused-parameter -s -I $src -I $editor -I $frontend -I $generated -I $shared `
        '-DJD_MENU_BALANCE' '-DJD_MENU_SHARED' $overlay @renderer @sharedSources `
        (Join-Path $shared 'frontend.cpp') (Join-Path $shared 'entry.cpp') (Join-Path $frontend 'unbalance_frontend.cpp') $gameplay @built `
        -ld3d11 -ld3d12 -ldxgi -ld3dcompiler_47 -ldwmapi -lgdi32 -lole32 -luser32 -o $dll
    if($LASTEXITCODE){throw 'UnBalance Pass overlay did not compile.'}
    Get-ChildItem -LiteralPath $out -Filter '*.lib' | Remove-Item
    $obsoleteStats=@('hellforge-stats.json','hellforge-stats.json.ingame.tmp')
    Get-ChildItem -LiteralPath $out -File -Recurse -Force | Where-Object {$_.Name -in $obsoleteStats} |
        Remove-Item -Force
    Copy-Item -LiteralPath (Join-Path $mod 'hellforge-mod.json'),(Join-Path $mod 'icon.png'),
        (Join-Path $mod 'README.md'),(Join-Path $mod 'UPGRADE.md'),(Join-Path $mod 'change-list.md'),
        (Join-Path $project 'LICENSE') -Destination $out
    Copy-StandaloneModChangelogs $mod $out
    Copy-Item -LiteralPath (Join-Path $imgui 'LICENSE.txt') -Destination (Join-Path $out 'imgui-LICENSE.txt')
    Copy-StandaloneModSources $out @($src,$frontend,$shared) -WithoutDevelopment
    Copy-Item -LiteralPath (Join-Path $generated 'unbalance_counts.h'),(Join-Path $generated 'unbalance_stats.inc') `
        -Destination (Join-Path $out 'source\src')
    Write-Output "Built standalone mod: $dll"
    if($Test){
        New-Item -ItemType Directory $testOut -Force|Out-Null
        $passivesTest=Join-Path $testOut 'unbalance_passives_test.exe'
        & $zig cc -target x86_64-windows-gnu -O1 -Wall -Werror -Wno-unused-parameter -I $sdk -I $generated `
            (Join-Path $mod 'tests\passives_test.c') -o $passivesTest
        if($LASTEXITCODE){throw 'The UnBalance Pass fixture did not compile.'}
        & $passivesTest
        if($LASTEXITCODE){throw 'The UnBalance Pass fixture failed.'}
        $settingsTest=Join-Path $testOut 'unbalance_settings_test.exe'
        $imguiCore=@($built|Where-Object {[IO.Path]::GetFileName($_) -notlike 'imgui_impl_*'})
        & $zig c++ @common -Wall -Werror -I $sdk -I $src -I $editor -I $generated -I $shared `
            (Join-Path $mod 'tests\settings_test.cpp') (Join-Path $editor 'json.cpp') @imguiCore -o $settingsTest
        if($LASTEXITCODE){throw 'The UnBalance Pass settings fixture did not compile.'}
        $integrationTest=Join-Path $testOut 'unbalance_menu_integration_test.exe'
        & $zig c++ @common -Wall -Werror -Wno-unused-parameter -I $sdk -I $src -I $editor -I $frontend -I $generated -I $shared `
            (Join-Path $mod 'tests\menu_integration_test.cpp') (Join-Path $frontend 'unbalance_frontend.cpp') `
            (Join-Path $editor 'json.cpp') $gameplay @imguiCore -o $integrationTest
        if($LASTEXITCODE){throw 'The UnBalance Pass menu integration fixture did not compile.'}
        $settingsDir=Join-Path $testOut ('unbalance-settings-'+[guid]::NewGuid())
        New-Item -ItemType Directory $settingsDir|Out-Null
        try {
            & $settingsTest $settingsDir
            if($LASTEXITCODE){throw 'The UnBalance Pass settings fixture failed.'}
            & $integrationTest $settingsDir
            if($LASTEXITCODE){throw 'The UnBalance Pass menu integration fixture failed.'}
        } finally {
            foreach($file in @('hellforge-jedsdeads-unbalance-pass.json','hellforge-jedsdeads-unbalance-pass.json.ingame.tmp',
                'hellforge-stats.json','hellforge-stats.json.ingame.tmp')){
                $path=Join-Path $settingsDir $file
                if(Test-Path -LiteralPath $path){Remove-Item -LiteralPath $path}
            }
            if(-not (Get-ChildItem -LiteralPath $settingsDir -Force)){Remove-Item -LiteralPath $settingsDir}
        }
    }
    Write-UnbalanceArchive $out $obsoleteStats
    return
}
if($JammerOverhaul){
    $mod=Join-Path $project 'examples\mymods\Stratagem Jammer Scramble'
    $sourceLeaks=@(Get-JammerPackageLeaks $mod -IgnoreWorkspace)
    if($sourceLeaks.Count){throw ('Move jammer development files into dot files or folders: '+($sourceLeaks -join ', '))}
    $src=Join-Path $mod 'src'
    $frontend=Join-Path $mod 'overlay'
    $editor=Join-Path $project 'native\editor'
    $sdk=Join-Path $project 'native\mod-sdk'
    $gameplay=Join-Path $objects 'jammer_overhaul.o'
    & $zig cc -target x86_64-windows-gnu -O2 -Wall -Werror -Wno-unused-parameter -I $sdk `
        '-Dhellforge_mod_init=JammerGameplayInit' -c (Join-Path $src 'jammer_scramble.c') -o $gameplay
    if($LASTEXITCODE){throw 'Jammer Overhaul gameplay did not compile.'}
    $dll=Join-Path $out 'jammer_overhaul.dll'
    $overlay=Build-MenuOverlay 'jammer' 'frontend.h' @($src,$frontend)
    $renderer=@('icons.cpp','json.cpp','sounds.cpp')|ForEach-Object {Join-Path $editor $_}
    & $zig c++ @common -shared -Wall -Werror -Wno-unused-parameter -s -I $src -I $frontend -I $editor -I $shared `
        '-DJD_MENU_JAMMER' '-DJD_MENU_SHARED' $overlay @renderer @sharedSources `
        (Join-Path $shared 'frontend.cpp') (Join-Path $shared 'entry.cpp') (Join-Path $frontend 'jammer_frontend.cpp') $gameplay @built `
        -ld3d11 -ld3d12 -ldxgi -ld3dcompiler_47 -ldwmapi -lgdi32 -lole32 -luser32 -o $dll
    if($LASTEXITCODE){throw 'Jammer Overhaul overlay did not compile.'}
    Get-ChildItem -LiteralPath $out -Filter '*.lib' | Remove-Item
    Copy-Item -LiteralPath (Join-Path $mod 'hellforge-mod.json'),(Join-Path $mod 'icon.png'),(Join-Path $project 'LICENSE') -Destination $out
    foreach($file in (Get-ChildItem -LiteralPath $mod -File|Where-Object {Test-StandaloneMarkdown $_.Name})){
        Copy-Item -LiteralPath $file.FullName -Destination $out
    }
    Copy-Item -LiteralPath (Join-Path $imgui 'LICENSE.txt') -Destination (Join-Path $out 'imgui-LICENSE.txt')
    Copy-StandaloneModSources $out @($src,$frontend,$shared) -WithoutDevelopment
    $packageLeaks=@(Get-JammerPackageLeaks $out)
    if($packageLeaks.Count){throw ('Move development files out of the jammer build output: '+($packageLeaks -join ', '))}
    Write-Output "Built standalone mod: $dll"
    if($Test){
        New-Item -ItemType Directory $testOut -Force|Out-Null
        Test-JammerPackaging
        foreach($fixture in @('tower_pairs_test','settings_test')){
            $executable=Join-Path $testOut ('jammer_'+$fixture+'.exe')
            & $zig cc -target x86_64-windows-gnu -O1 -UNDEBUG -Wall -Werror -Wno-unused-parameter -I $sdk `
                (Join-Path $mod ('.tests\'+$fixture+'.c')) -o $executable
            if($LASTEXITCODE){throw "The jammer $fixture fixture did not compile."}
            Push-Location $testOut
            try { & $executable; if($LASTEXITCODE){throw "The jammer $fixture fixture failed."} }
            finally { Pop-Location }
        }
        $headerTest=Join-Path $testOut 'jammer_settings_header_test.exe'
        & $zig c++ @common -Wall -Werror -Wno-unused-parameter -I $sdk `
            (Join-Path $mod '.tests\settings_header_cpp_test.cpp') $gameplay -o $headerTest
        if($LASTEXITCODE){throw 'The jammer C++ settings interface did not compile.'}
        & $headerTest
        if($LASTEXITCODE){throw 'The jammer C++ settings interface fixture failed.'}
        $frontendTest=Join-Path $testOut 'jammer_menu_frontend_test.exe'
        $imguiCore=@($built|Where-Object {[IO.Path]::GetFileName($_) -notlike 'imgui_impl_*'})
        & $zig c++ @common -Wall -Werror -Wno-unused-parameter -I $src -I $shared `
            (Join-Path $mod '.tests\menu_frontend_test.cpp') (Join-Path $shared 'theme.cpp') @imguiCore -o $frontendTest
        if($LASTEXITCODE){throw 'The jammer menu frontend fixture did not compile.'}
        & $frontendTest
        if($LASTEXITCODE){throw 'The jammer menu frontend fixture failed.'}
    }
    return
}
if($SpendMyResources){
    $mod=Join-Path $project 'examples/mymods/SpendMyResources'
    $src=Join-Path $mod 'src'
    $editor=Join-Path $project 'native/editor'
    $blueprintDir=Join-Path $src 'config\blueprints'
    $blueprints=@(Get-ChildItem -LiteralPath $blueprintDir -File -Filter '*.json' | Sort-Object Name)
    if(-not $blueprints.Count){throw 'No Spend My Resources configuration blueprints found.'}
    foreach($file in (Get-ChildItem -LiteralPath $out -Filter '*.json' -File)){
        if($file.Name -eq 'hellforge-mod.json'){continue}
        $source=Join-Path $blueprintDir $file.Name
        if(!(Test-Path -LiteralPath $source -PathType Leaf) -or (Get-FileHash -LiteralPath $file.FullName).Hash -ne (Get-FileHash -LiteralPath $source).Hash){
            throw "Move $($file.FullName) out of the build output to preserve it; local settings must not be distributed."
        }
        Remove-Item -LiteralPath $file.FullName
    }
    # Byte escapes preserve the source encoding and line endings in the files players edit.
    $entries=foreach($file in $blueprints){
        $bytes=[BitConverter]::ToString([IO.File]::ReadAllBytes($file.FullName)).Replace('-','\x')
        '    {"'+$file.Name+'", "\x'+$bytes+'"},'
    }
    [IO.File]::WriteAllLines((Join-Path $objects 'smr_config_blueprints.inc'), [string[]]$entries)
    $catalogue=Get-Content -LiteralPath (Join-Path $project 'mappings\catalog.json') -Raw -Encoding UTF8 | ConvertFrom-Json
    $extraNames=foreach($entry in ($catalogue.stratagems.PSObject.Properties | Sort-Object Name)){
        '    {{{0}u, "{1}"}},' -f ([uint32]$entry.Value.id), $entry.Name.Replace('\','\\').Replace('"','\"')
    }
    [IO.File]::WriteAllLines((Join-Path $objects 'smr_extra_names.inc'), [string[]]$extraNames)
    # Vanilla extra picks use this catalogue; the loader checks mod-added picks' packages at checkout.
    $references=Get-Content -LiteralPath (Join-Path $project 'mappings\references.json') -Raw -Encoding UTF8 | ConvertFrom-Json
    $packageCatalogue=$references.packages
    $packageLines=foreach($id in ($packageCatalogue.PSObject.Properties.Name | ForEach-Object {[Convert]::ToUInt64($_.Substring(2),16)} | Sort-Object)){
        '    UINT64_C(0x{0:X16}),' -f $id
    }
    if(-not $packageLines){throw 'No packages were found in mappings\references.json.'}
    [IO.File]::WriteAllLines((Join-Path $objects 'smr_package_catalogue.inc'), [string[]]$packageLines)
    $projectileLines=foreach($row in $references.projectiles){
        '    {{{0}u, UINT64_C({1})}},' -f $row.type, $row.package
    }
    if(-not $projectileLines){throw 'No projectiles were found in mappings\references.json.'}
    [IO.File]::WriteAllLines((Join-Path $objects 'smr_equipment_projectiles.inc'), [string[]]$projectileLines)
    $explosionLines=foreach($row in $references.explosions){
        $first=if($row.packages.Count -gt 0){$row.packages[0]}else{'0'}
        $second=if($row.packages.Count -gt 1){$row.packages[1]}else{'0'}
        '    {{{0}u, UINT64_C({1}), UINT64_C({2})}},' -f $row.type, $first, $second
    }
    if(-not $explosionLines){throw 'No explosions were found in mappings\references.json.'}
    [IO.File]::WriteAllLines((Join-Path $objects 'smr_equipment_explosions.inc'), [string[]]$explosionLines)
    # Kill rewards: the hostile enemy units, sorted by resource for a binary search. SEAF and civilians are not enemies.
    $entities=(Get-Content -LiteralPath (Join-Path $project 'mappings\entities.json') -Raw -Encoding UTF8 | ConvertFrom-Json).entities
    $enemies=foreach($entry in $entities.PSObject.Properties){
        if($entry.Value.kind -ne 'enemy' -or $entry.Value.faction -eq 'super_earth'){continue}
        [pscustomobject]@{resource=[Convert]::ToUInt64($entry.Value.resource.Substring(2),16);label=$entry.Value.label}
    }
    if(-not $enemies){throw 'No enemies were found in mappings\entities.json.'}
    $enemyLines=foreach($enemy in ($enemies | Sort-Object resource)){
        '    {{UINT64_C(0x{0:X16}), "{1}"}},' -f $enemy.resource, $enemy.label.Replace('\','\\').Replace('"','\"')
    }
    [IO.File]::WriteAllLines((Join-Path $objects 'smr_enemies.inc'), [string[]]$enemyLines)
    # Helldiver upgrades: ammo and throwable counts by loadout id.
    $schema=Get-Content -LiteralPath (Join-Path $project 'src\HellForge.Core\stats-schema.json') -Raw -Encoding UTF8 | ConvertFrom-Json
    $helperFields=foreach($weapon in $schema.targets.weapons.PSObject.Properties){
        if($weapon.Value.slot -notin @('primary','secondary')){continue}
        foreach($field in $weapon.Value.fields.PSObject.Properties){
            if($field.Name -notlike 'weapon_function.*' -or $field.Value.kind -ne 'component'){continue}
            '    {{"{0}", "{1}", "{2}", "{3}", {4}u, "{5}", {6}}},' -f `
                $weapon.Name.Replace('\','\\').Replace('"','\"'), $field.Name, $field.Value.component,
                $field.Value.resource, $field.Value.offset, $field.Value.storage, $field.Value.shared.ToString().ToLowerInvariant()
        }
    }
    if(-not $helperFields){throw 'No editor helper fields were found in the stats schema.'}
    [IO.File]::WriteAllLines((Join-Path $objects 'smr_equipment_helper_fields.inc'), [string[]]$helperFields)
    $attachments=Get-Content -LiteralPath (Join-Path $project 'mappings\attachments.json') -Raw -Encoding UTF8 | ConvertFrom-Json
    $itemSlots=@{primary=0;secondary=1;throwable=2}
    function Get-JsonValue($object,[string]$name){ if($null -eq $object){return $null}; $p=$object.PSObject.Properties[$name]; if($p){$p.Value} }
    $priceCategories=@{'1'='SMR_PRICE_PRIMARY';'3'='SMR_PRICE_SECONDARY';'4'='SMR_PRICE_THROWABLE'}
    $armoryStratagems=@{}
    $priceChoices=foreach($entry in ($catalogue.items.PSObject.Properties | Sort-Object Name)){
        if((Get-JsonValue $entry.Value 'note') -notmatch '^armory type (\d+)$'){continue}
        $type=$Matches[1]
        $id=[Convert]::ToUInt32($entry.Value.id,16)
        if($type -eq '6'){$armoryStratagems[$id]=$true;continue}
        if($priceCategories.ContainsKey($type)){
            '    {{{0}u, "{1}", {2}}},' -f $id, $entry.Name.Replace('\','\\').Replace('"','\"'), $priceCategories[$type]
        }
    }
    # Match the armory item rather than offering mission grants from the raw stratagem table.
    $priceChoices+=foreach($entry in ($catalogue.stratagems.PSObject.Properties | Sort-Object Name)){
        if((Get-JsonValue $entry.Value 'note') -match 'stable id ([a-f0-9]+)$' -and
            $armoryStratagems.ContainsKey([Convert]::ToUInt32($Matches[1],16))){
            '    {{{0}u, "{1}", SMR_PRICE_STRATAGEM}},' -f ([uint32]$entry.Value.id), $entry.Name.Replace('\','\\').Replace('"','\"')
        }
    }
    [IO.File]::WriteAllLines((Join-Path $objects 'smr_price_choices.inc'), [string[]]$priceChoices)
    $equipmentWeapons=foreach($entry in ($schema.targets.weapons.PSObject.Properties | Sort-Object Name)){
        $slot=[string]$entry.Value.slot
        if($slot -notin @('primary','secondary')){continue}
        $id=Get-JsonValue (Get-JsonValue $catalogue.items $entry.Name) 'id'
        if(-not $id){
            # Some items are listed in the armory catalogue under their designation only.
            $item=Get-JsonValue $catalogue.items ($entry.Name -split ' ',2)[0]
            $armoryType=if($slot -eq 'secondary'){3}else{1}
            if((Get-JsonValue $item 'note') -match "^armory type $armoryType\b"){$id=Get-JsonValue $item 'id'}
        }
        # A stats target without a corresponding armory item is not a selectable loadout pick.
        if(-not $id){continue}
        $fields=$entry.Value.fields
        $damage=Get-JsonValue $fields 'damage.standard_damage'
        if(-not $damage){$damage=Get-JsonValue $fields 'damage.primary.standard_damage'}
        $impact=Get-JsonValue $fields 'explosion.primary.impact.damage.standard_damage'
        $explosion=Get-JsonValue $fields 'explosion.primary.impact.outer_radius'
        $entity=Get-JsonValue (Get-JsonValue $fields 'weapon.fire_rate') 'resource'
        if(-not $entity){$entity=Get-JsonValue (Get-JsonValue $fields 'weapon.ergonomics') 'resource'}
        if(-not $entity){$entity=Get-JsonValue (Get-JsonValue $catalogue.entities $entry.Name) 'id'}
        if(-not $entity){throw "No equipment entity found for $($entry.Name)."}
        '    {{{0}u, "{1}", {{{2}u, {3}u, {4}u, UINT64_C({5})}}}},' -f ([Convert]::ToUInt32($id,16)),
            $entry.Name.Replace('\','\\').Replace('"','\"'), [uint32](Get-JsonValue $damage 'record'),
            [uint32](Get-JsonValue $impact 'record'), [uint32](Get-JsonValue $explosion 'record'), $entity
    }
    if(-not $equipmentWeapons){throw 'No equipment loadout items were found in the stats schema.'}
    [IO.File]::WriteAllLines((Join-Path $objects 'smr_equipment_weapons.inc'), [string[]]$equipmentWeapons)
    $throwableIds=foreach($entry in $catalogue.items.PSObject.Properties){
        if((Get-JsonValue $entry.Value 'note') -match '^armory type 4\b'){
            '    {0}u,' -f ([Convert]::ToUInt32($entry.Value.id,16))
        }
    }
    if(-not $throwableIds){throw 'No throwable loadout IDs were found in the armory catalogue.'}
    [IO.File]::WriteAllLines((Join-Path $objects 'smr_equipment_throwable_ids.inc'), [string[]]$throwableIds)
    function Format-HelldiverItem($id,$slot,$kind,$fields,$resource,$record,[bool]$delta,[bool]$shared){
        $parts=foreach($field in $fields){'{{"{0}", {1}}}' -f $field.component, $field.offset}
        '    {{{0}u, {1}, {2}, {3}, {4}, {5}, UINT64_C({6}), {7}, {{{8}}}}},' -f $id, $slot, [int]$delta, [int]$shared,
            $fields.Count, $kind, $resource, $(if($null -eq $record){0}else{$record}), ($parts -join ', ')
    }
    $heatsinkFields=@('heatsink.starting','heatsink.spare')
    $helldiverItems=foreach($group in @(
        @{targets=$schema.targets.weapons;kind='AMMO_MAGAZINES';fields=@('magazine.starting_magazines','magazine.spare_magazines')},
        @{targets=$schema.targets.weapons;kind='AMMO_RESERVE';fields=@('rounds.starting_rounds','rounds.spare_rounds')},
        @{targets=$schema.targets.weapons;kind='AMMO_RESERVE';fields=$heatsinkFields},
        @{targets=$schema.targets.throwables;kind='AMMO_THROWABLES';fields=@('throwable.starting_count','throwable.max_count','throwable.count_from_supply')})){
        foreach($entry in ($group.targets.PSObject.Properties | Sort-Object Name)){
            $slot=$itemSlots[[string](Get-JsonValue $entry.Value 'slot')]
            $itemName=if($entry.Name -eq 'LAS-58 Talon'){'LAS-58'}else{$entry.Name}
            $item=Get-JsonValue $catalogue.items $itemName
            if($null -eq $slot -or -not $item -or -not (Get-JsonValue $item 'id')){continue}
            $fields=@(foreach($name in $group.fields){Get-JsonValue (Get-JsonValue $entry.Value 'fields') $name})
            if(@($fields|Where-Object{$_}).Count -eq $group.fields.Count){
                $first=$fields[0]
                $delta=$first.kind -eq 'EntityDelta'
                $record=Get-JsonValue $first 'record'
                if(($delta -or $first.kind -eq 'component') -and
                    -not @($fields|Where-Object{$_.kind -ne $first.kind -or $_.resource -ne $first.resource -or
                        (Get-JsonValue $_ 'record') -ne $record -or $_.storage -ne 'u32'}).Count){
                    Format-HelldiverItem $item.id $slot $group.kind $fields $first.resource $record $delta ([bool]$first.shared)
                }
            }
            if($group.fields[0] -ne 'heatsink.starting'){continue}
            # A fitted heatsink can overwrite the weapon's counts when it spawns.
            $magazine=Get-JsonValue (Get-JsonValue $attachments.weapons $entry.Name) 'magazine'
            foreach($key in (Get-JsonValue $magazine 'attachments')){
                $attachment=Get-JsonValue $attachments.attachments $key
                if($attachment.kind -ne 'heatsink'){continue}
                $overrides=@($attachment.fields | Where-Object {$_.id -in $heatsinkFields -and $_.storage -eq 'u32'})
                if($overrides.Count){
                    Format-HelldiverItem $item.id $slot $group.kind $overrides $attachment.resource $attachment.record $true $true
                }
            }
        }
    }
    if(-not $helldiverItems){throw 'No Helldiver upgrade items were found in the stats schema.'}
    [IO.File]::WriteAllLines((Join-Path $objects 'smr_helldiver_items.inc'), [string[]]$helldiverItems)
    $gameplay=Join-Path $objects 'spend_my_resources.o'
    & $zig cc -target x86_64-windows-gnu -O2 -Wall -Werror -Wno-unused-parameter -I (Join-Path $project 'native/mod-sdk') -I $objects `
        -c (Join-Path $src 'spend_my_resources.c') -o $gameplay
    if($LASTEXITCODE){throw 'Spend My Resources gameplay did not compile.'}
    $dll=Join-Path $out 'spend_my_resources.dll'
    $frontend=@(
        'shop\shop_frontend.cpp','shop\upgrade_loadouts.cpp','shop\frontend\widgets.cpp','shop\frontend\layout.cpp',
        'shop\frontend\config.cpp','shop\frontend\equipment_settings.cpp','shop\frontend\upgrade_settings.cpp','shop\frontend\loadouts.cpp',
        'shop\frontend\kill_counter.cpp','shop\frontend\kill_audio.cpp','shop\frontend\checkout.cpp','shop\frontend\destroyer_panel.cpp',
        'shop\frontend\helldiver_panel.cpp','shop\frontend\equipment_panel.cpp','shop\frontend\stratagem_panel.cpp',
        'shop\frontend\exchange.cpp'
    )|ForEach-Object {Join-Path $src $_}
    $frontend+=Join-Path $imgui 'misc\cpp\imgui_stdlib.cpp'
    $storage=@(
        'config\config_path.cpp','config\prices.cpp','config\modded_content.cpp','config\upgrade_config.cpp',
        'config\equipment_config.cpp','config\equipment_import.cpp','currency\currency_ledger.cpp'
    )|ForEach-Object {Join-Path $src $_}
    $overlay=Build-MenuOverlay 'smr' 'shop/shop_frontend.h' @($src,$objects)
    & $zig c++ @common -shared -Wall -Werror -Wno-unused-parameter -s -I $src -I $editor -I $objects -I $shared '-DJD_MENU_SMR' '-DJD_MENU_SHARED' `
        $overlay (Join-Path $editor 'icons.cpp') (Join-Path $editor 'json.cpp') @sharedSources (Join-Path $shared 'entry.cpp') @frontend @storage $gameplay @built `
        -ld3d11 -ld3d12 -ldxgi -ld3dcompiler_47 -ldwmapi -lgdi32 -lole32 -luser32 -o $dll
    if($LASTEXITCODE){throw 'Spend My Resources overlay did not compile.'}
    $imageOut=Join-Path $out 'images'
    New-Item -ItemType Directory $imageOut -Force|Out-Null
    $svgNames=@('Requisition_Slip','Common_Sample_Icon','Rare_Sample_Icon','Super_Sample_Icon')
    $imageSrc=Join-Path $src 'images'
    $available=@($svgNames|Where-Object{Test-Path -LiteralPath (Join-Path $imageSrc ($_+'.svg')) -PathType Leaf})
    $svgTool=Join-Path $objects 'smr_svg_to_png.exe'
    if($available.Count -or $Test){
        & $zig c++ -target x86_64-windows-gnu -O2 -std=c++17 -Wall -Werror -municode `
            (Join-Path $src 'svg_to_png.cpp') -ld3d11 -ldxgi -ld2d1 -lwindowscodecs -lole32 -lshlwapi -luuid -o $svgTool
        if($LASTEXITCODE){throw 'The currency SVG converter did not compile.'}
    }
    foreach($name in $svgNames){
        $source=Join-Path $imageSrc ($name+'.svg')
        $destination=Join-Path $imageOut ($name+'.png')
        if(-not(Test-Path -LiteralPath $source -PathType Leaf)){
            Write-Warning "Optional currency SVG not found: $source. Any existing PNG is retained."
            continue
        }
        $temporary=Join-Path $objects ('smr-svg-'+[guid]::NewGuid()+'.png')
        try {
            & $svgTool $source $temporary
            if($LASTEXITCODE){throw "The currency SVG could not be rendered: $source"}
            Move-Item -LiteralPath $temporary -Destination $destination -Force
        } finally {
            if(Test-Path -LiteralPath $temporary){Remove-Item -LiteralPath $temporary}
        }
    }
    Copy-Item -LiteralPath (Join-Path $project 'data\forge-credits\currency-icon.png') -Destination (Join-Path $imageOut 'Forge_Credit.png') -Force
    # A stock UI cue needs no audio patches in the standalone package.
    foreach($archive in @('f6fb08cc02d24255','fc5b6bff0db90aab')){
        foreach($suffix in @('.patch_0','.patch_0.gpu_resources')){
            $patch=Join-Path $out ('data\'+$archive+$suffix)
            if(Test-Path -LiteralPath $patch -PathType Leaf){Remove-Item -LiteralPath $patch}
        }
    }
    Get-ChildItem -LiteralPath $out -Filter '*.lib' | Remove-Item
    Copy-Item -LiteralPath (Join-Path $mod 'hellforge-mod.json'),(Join-Path $mod 'icon.png'),(Join-Path $mod 'README.md'),(Join-Path $project 'LICENSE') -Destination $out
    Copy-StandaloneModChangelogs $mod $out
    Copy-Item -LiteralPath (Join-Path $imgui 'LICENSE.txt') -Destination (Join-Path $out 'imgui-LICENSE.txt')
    Copy-StandaloneModSources $out @($src,$shared) -WithoutDevelopment
    Write-Output "Built standalone mod: $dll"
    if($Test){
        New-Item -ItemType Directory $testOut -Force|Out-Null
        $pickerPricesTest=Join-Path $testOut 'picker_prices_test.exe'
        & $zig c++ -target x86_64-windows-gnu -O1 -std=c++17 -Wall -Werror -I (Join-Path $project 'native\mod-sdk') -I $editor `
            (Join-Path $mod 'test\picker_prices_test.cpp') (Join-Path $editor 'json.cpp') -o $pickerPricesTest
        if($LASTEXITCODE){throw 'The picker price audit did not compile.'}
        & $pickerPricesTest (Join-Path $project 'mappings\catalog.json')
        if($LASTEXITCODE){throw 'The picker price audit failed.'}
        $checkoutTest=Join-Path $testOut 'checkout_frontend_test.exe'
        & $zig c++ @common -Wall -Werror -Wno-unused-parameter -I $src -I $editor -I $objects -I $shared `
            (Join-Path $mod 'test/checkout_frontend_test.cpp') (Join-Path $editor 'icons.cpp') (Join-Path $editor 'json.cpp') @sharedSources @frontend @storage @built `
            -ld3d11 -ld3d12 -ldxgi -ld3dcompiler_47 -ldwmapi -lgdi32 -lole32 -o $checkoutTest
        if($LASTEXITCODE){throw 'The checkout frontend fixture did not compile.'}
        # Keep screenshots available even if a later gameplay fixture fails.
        & $checkoutTest (Join-Path $testOut 'destroyer-upgrades.bmp') '-' $out
        if($LASTEXITCODE){throw 'The checkout frontend fixture failed.'}
        & $checkoutTest '--kill-audio' $out
        if($LASTEXITCODE){throw 'The kill reward audio fixture failed.'}
        $shopTest=Join-Path $testOut 'shop_test.exe'
        & $zig cc -target x86_64-windows-gnu -O1 -Wall -Werror -Wno-unused-parameter -I (Join-Path $project 'native/mod-sdk') -I $objects `
            (Join-Path $mod 'test/shop_test.c') -o $shopTest
        if($LASTEXITCODE){throw 'The resource shop fixture did not compile.'}
        & $shopTest
        if($LASTEXITCODE){throw 'The resource shop fixture failed.'}
        $ledgerTest=Join-Path $testOut 'currency_ledger_test.exe'
        & $zig c++ -target x86_64-windows-gnu -O1 -std=c++17 -Wall -Werror -I (Join-Path $project 'native/mod-sdk') -I $editor `
            (Join-Path $mod 'test/currency_ledger_test.cpp') (Join-Path $editor 'json.cpp') -o $ledgerTest
        if($LASTEXITCODE){throw 'The currency ledger fixture did not compile.'}
        & $ledgerTest
        if($LASTEXITCODE){throw 'The currency ledger fixture failed.'}
        $pricesTest=Join-Path $testOut 'prices_test.exe'
        & $zig c++ -target x86_64-windows-gnu -O1 -std=c++17 -Wall -Werror -I (Join-Path $project 'native/mod-sdk') -I $editor -I $objects `
            (Join-Path $mod 'test/prices_test.cpp') (Join-Path $src 'config\config_path.cpp') `
            (Join-Path $src 'config\equipment_config.cpp') -o $pricesTest
        if($LASTEXITCODE){throw 'The price list fixture did not compile.'}
        $priceInputs=@('prices.json','destroyer-upgrades.json','helldiver-upgrades.json','kill-rewards.json','equipment-upgrades.json','exchange-rates.json') | ForEach-Object {Join-Path $blueprintDir $_}
        & $pricesTest @priceInputs
        if($LASTEXITCODE){throw 'The price list fixture failed.'}
        $moddedContentTest=Join-Path $testOut 'modded_content_test.exe'
        & $zig c++ -target x86_64-windows-gnu -O1 -std=c++17 -Wall -Werror -Wno-unused-parameter `
            -I (Join-Path $project 'native/mod-sdk') -I $editor -I $src -I $objects `
            (Join-Path $mod 'test/modded_content_test.cpp') (Join-Path $src 'config\modded_content.cpp') `
            (Join-Path $src 'config\prices.cpp') (Join-Path $src 'config\upgrade_config.cpp') `
            (Join-Path $src 'config\config_path.cpp') (Join-Path $src 'config\equipment_config.cpp') `
            (Join-Path $editor 'json.cpp') -o $moddedContentTest
        if($LASTEXITCODE){throw 'The modded content fixture did not compile.'}
        & $moddedContentTest $blueprints.FullName
        if($LASTEXITCODE){throw 'The modded content fixture failed.'}
        $fixture=(New-Item -ItemType Directory -Path (Join-Path $testOut ('smr-icons-'+[guid]::NewGuid()))).FullName
        try {
            $valid=Join-Path $fixture 'valid\images'
            $partial=Join-Path $fixture 'partial\images'
            New-Item -ItemType Directory $valid,$partial -Force|Out-Null
            $fixtureSvg=Join-Path $fixture 'icon.svg'
            $fixturePng=Join-Path $fixture 'icon.png'
            [IO.File]::WriteAllText($fixtureSvg, '<svg xmlns="http://www.w3.org/2000/svg" width="100%" height="100%" viewBox="0 0 128 128"><clipPath id="clip"><rect x="0" y="0" width="48" height="64"/></clipPath><g transform="translate(16 16)" clip-path="url(#clip)"><path d="M0 0 H64 V64 H0 Z" style="fill:rgb(255,0,0)"/><path d="M32 32 H64 V64 H32 Z" style="fill:rgb(0,0,255)"/></g></svg>')
            & $svgTool $fixtureSvg $fixturePng
            if($LASTEXITCODE){throw 'The synthetic currency SVG did not render.'}
            foreach($file in @('Requisition_Slip.png','Common_Sample_Icon.png','Rare_Sample_Icon.png','Super_Sample_Icon.png','Forge_Credit.png')){
                Copy-Item -LiteralPath $fixturePng -Destination (Join-Path $valid $file)
                if($file -notin @('Common_Sample_Icon.png','Rare_Sample_Icon.png')){
                    Copy-Item -LiteralPath $fixturePng -Destination (Join-Path $partial $file)
                }
            }
            [IO.File]::WriteAllText((Join-Path $partial 'Rare_Sample_Icon.png'), 'not an image')
            foreach($bad in @('<svg', '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 128 128"></svg>')){
                [IO.File]::WriteAllText($fixtureSvg, $bad)
                $oldPreference=$ErrorActionPreference
                try {
                    $ErrorActionPreference='Continue'
                    & $svgTool $fixtureSvg (Join-Path $fixture 'invalid.png') 2>$null
                    $failed=$LASTEXITCODE
                } finally { $ErrorActionPreference=$oldPreference }
                if(-not $failed){throw 'The currency SVG converter accepted an invalid or empty image.'}
            }
            & $checkoutTest '--currency-icons' $fixture
            if($LASTEXITCODE){throw 'The Direct3D 11 currency icon fixture failed.'}
            & $checkoutTest '--currency-icons12' $fixture
            if($LASTEXITCODE){throw 'The Direct3D 12 currency icon fixture failed.'}
        } finally {
            Remove-Item -LiteralPath $fixture -Recurse -Force
        }
        Build-OverlayTest
        $oldD3D11=$env:HELLFORGE_EDITOR_TEST_D3D11
        $oldShop=$env:HELLFORGE_OVERLAY_TEST_SHOP
        $oldLocal=$env:LOCALAPPDATA
        $local=(New-Item -ItemType Directory -Path (Join-Path $testOut ('smr-local-'+[guid]::NewGuid()))).FullName
        try {
            $env:LOCALAPPDATA=$local
            $env:HELLFORGE_OVERLAY_TEST_SHOP='1'
            $env:HELLFORGE_EDITOR_TEST_D3D11=$null
            & (Join-Path $testOut 'overlay_test.exe') $dll (Join-Path $testOut 'shop-d3d12.bmp')
            if($LASTEXITCODE){throw 'The Direct3D 12 shop overlay test failed.'}
            $env:HELLFORGE_EDITOR_TEST_D3D11='1'
            & (Join-Path $testOut 'overlay_test.exe') $dll (Join-Path $testOut 'shop-d3d11.bmp')
            if($LASTEXITCODE){throw 'The Direct3D 11 shop overlay test failed.'}
        } finally {
            $env:HELLFORGE_EDITOR_TEST_D3D11=$oldD3D11
            $env:HELLFORGE_OVERLAY_TEST_SHOP=$oldShop
            $env:LOCALAPPDATA=$oldLocal
            Remove-Item -LiteralPath $local -Recurse -Force
        }
    }
    return
}
$editorSources=@('editor.cpp','app.cpp','app_values.cpp','app_staging.cpp','app_widgets.cpp','app_page.cpp','app_presets.cpp','app_mods_logs.cpp','app_sync.cpp','app_lobbies.cpp','app_keys.cpp','app_browse.cpp','app_views.cpp','canvas.cpp','catalog.cpp','icons.cpp','json.cpp','local_stats.cpp','sounds.cpp','translate.cpp')|ForEach-Object{Join-Path $project ('native/editor/'+$_)}
& $zig c++ @common -shared -Wall -Werror -Wno-unused-parameter -s @editorSources @built `
    -ld3d11 -ld3d12 -ldxgi -ld3dcompiler_47 -ldwmapi -lgdi32 -lole32 -luser32 -o (Join-Path $out 'hellforge_editor.dll')
if($LASTEXITCODE){throw 'The editor did not compile.'}
Get-ChildItem -LiteralPath $out -Filter '*.lib'|Remove-Item
Copy-Item -LiteralPath (Join-Path $project 'native/editor/hellforge-mod.json') -Destination $out
# its picture on the launcher's Mods page (the manifest's "icon")
Copy-Item -LiteralPath (Join-Path $project 'native/editor/assets/editor-logo.png') -Destination (Join-Path $out 'icon.png')
# the word lists of its translations (docs/editor-translations.md), where there are any; none left from an older build,
# since Publish-HellForge.ps1 ships this folder
$translations=Join-Path $project 'native/editor/translations'
if(Test-Path -LiteralPath (Join-Path $out 'translations')){Remove-Item -LiteralPath (Join-Path $out 'translations') -Recurse -Force}
if(Test-Path -LiteralPath $translations){
    New-Item -ItemType Directory (Join-Path $out 'translations') -Force|Out-Null
    Copy-Item -Path (Join-Path $translations '*.tsv') -Destination (Join-Path $out 'translations') -Force
}
# The catalogue (HellForge's EditorCatalog.cs), and with -Install the icons and fonts from that installation's game copy (EditorIcons.cs, EditorFonts.cs:
# the player's own game files, read there; they are never part of a build anyone else gets).
$dataArgs=@('editor-data','--out',$out)
if($Install){$dataArgs+=@('--install',$Install)}
& dotnet run --project (Join-Path $project 'src/HellForge.Cli') -v q -- @dataArgs|Out-Null
if($LASTEXITCODE){throw 'The editor catalogue could not be made.'}
Copy-Item -LiteralPath (Join-Path $imgui 'LICENSE.txt') -Destination (Join-Path $out 'imgui-LICENSE.txt')
Write-Output ('Built {0} ({1:N0} KB)' -f (Join-Path $out 'hellforge_editor.dll'),((Get-Item (Join-Path $out 'hellforge_editor.dll')).Length/1KB))
if($Test -and -not $SkipOverlayTest){
    Build-OverlayTest
    # a big HD2R Editor preset, where there is one (artifacts/presets; never committed): the editor must stay fast with it
    $big=Join-Path $project 'artifacts/presets/Black-Wolfs-balance.hd2rpreset.json'
    $env:HF_TEST_BIG_PRESET=if(Test-Path -LiteralPath $big){$big}else{''}
    & (Join-Path $testOut 'overlay_test.exe') (Join-Path $out 'hellforge_editor.dll') (Join-Path $testOut 'screen.bmp') $out
    if($LASTEXITCODE){throw 'The overlay test failed.'}
    # again on a Direct3D 11 swap chain, as the game draws with --use-d3d11
    $env:HELLFORGE_EDITOR_TEST_D3D11='1'
    try { & (Join-Path $testOut 'overlay_test.exe') (Join-Path $out 'hellforge_editor.dll') (Join-Path $testOut 'screen11.bmp') $out }
    finally { Remove-Item Env:HELLFORGE_EDITOR_TEST_D3D11 }
    if($LASTEXITCODE){throw 'The overlay test failed on Direct3D 11.'}
    # HDR, forced (an SDR desktop shows the values as they are): HDR10 on Direct3D 12, whose colours the test checks are
    # PQ-encoded at 200 nits, and scRGB on Direct3D 11 (the other renderer and shader compile and draw)
    $env:HELLFORGE_EDITOR_HDR='pq:200'
    try { & (Join-Path $testOut 'overlay_test.exe') (Join-Path $out 'hellforge_editor.dll') (Join-Path $testOut 'screen-hdr.bmp') $out }
    finally { Remove-Item Env:HELLFORGE_EDITOR_HDR }
    if($LASTEXITCODE){throw 'The overlay test failed in HDR10.'}
    $env:HELLFORGE_EDITOR_HDR='scrgb:200'; $env:HELLFORGE_EDITOR_TEST_D3D11='1'
    try { & (Join-Path $testOut 'overlay_test.exe') (Join-Path $out 'hellforge_editor.dll') (Join-Path $testOut 'screen11-scrgb.bmp') $out }
    finally { Remove-Item Env:HELLFORGE_EDITOR_HDR; Remove-Item Env:HELLFORGE_EDITOR_TEST_D3D11 }
    if($LASTEXITCODE){throw 'The overlay test failed in scRGB on Direct3D 11.'}
}
if($Test){
    $testOut=Join-Path $project 'artifacts/editor/test'
    New-Item -ItemType Directory $testOut -Force|Out-Null
    & $zig c++ -target x86_64-windows-gnu -O1 -std=c++17 -Wall -Werror (Join-Path $project 'native/editor/test/local_stats_test.cpp') `
        (Join-Path $project 'native/editor/local_stats.cpp') (Join-Path $project 'native/editor/json.cpp') -o (Join-Path $testOut 'local_stats_test.exe')
    if($LASTEXITCODE){throw 'The Local Stats test did not compile.'}
    & (Join-Path $testOut 'local_stats_test.exe')
    if($LASTEXITCODE){throw 'The Local Stats test failed.'}
    & $zig c++ -target x86_64-windows-gnu -O1 -std=c++17 -Wall -Werror (Join-Path $project 'native/editor/test/translate_test.cpp') `
        (Join-Path $project 'native/editor/translate.cpp') -o (Join-Path $testOut 'translate_test.exe')
    if($LASTEXITCODE){throw 'The translation test did not compile.'}
    & (Join-Path $testOut 'translate_test.exe')
    if($LASTEXITCODE){throw 'The translation test failed.'}
    & $zig c++ -target x86_64-windows-gnu -O1 -std=c++17 -Wall -Werror (Join-Path $project 'native/editor/test/range_test.cpp') `
        -o (Join-Path $testOut 'range_test.exe')
    if($LASTEXITCODE){throw 'The range test did not compile.'}
    & (Join-Path $testOut 'range_test.exe')
    if($LASTEXITCODE){throw 'The range test failed.'}
}
if($Install){
    $target=Join-Path $Install 'mods/hellforge-editor'
    New-Item -ItemType Directory $target -Force|Out-Null
    Copy-Item -Path (Join-Path $out '*') -Destination $target -Force
    Write-Output ('Copied into '+$target)
}
