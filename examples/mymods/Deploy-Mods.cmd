@echo off
setlocal EnableExtensions DisableDelayedExpansion
rem Run with the game closed. Optionally pass the path to the game's mods folder.
set "destination=C:\Users\psige\Documents\HellForge\mods"
if not "%~1"=="" set "destination=%~f1"

rem Build prebuilt mods before copying anything, so a failed build cannot deploy an old DLL.
set "artifacts=%~dp0..\..\artifacts"
set "unbalanceMod=JedsDead's Unbalance Pass"
set "jammerMod=Stratagem Jammer Scramble"
set "debugMod=JedsDead's Debug Menu"
call :buildPackage "SpendMyResources" -SpendMyResources "%artifacts%\SpendMyResources\spend_my_resources.dll"
if errorlevel 1 goto :buildFailed
call :buildPackage "%unbalanceMod%" -UnbalancePass "%artifacts%\UnbalancePass\unbalance_pass.dll"
if errorlevel 1 goto :buildFailed
call :buildPackage "%jammerMod%" -JammerOverhaul "%artifacts%\JammerOverhaul\jammer_overhaul.dll"
if errorlevel 1 goto :buildFailed
call :buildPackage "%debugMod%" -DebugMenu "%artifacts%\DebugMenu\debug_menu.dll"
if errorlevel 1 goto :buildFailed

set "deployed="
for /d %%D in ("%~dp0*") do (
  if exist "%%~fD\hellforge-mod.json" if not exist "%%~fD\hellforge-mod.json\" (
    if /I "%%~nxD"=="SpendMyResources" (
      call :deployPrebuilt "%artifacts%\SpendMyResources" "%%~nxD" "SpendMyResources"
    ) else if /I "%%~nxD"=="JedsDead's Jump Pack Rework" (
      call :deployJumpPack "%%~fD" "%%~nxD" "JumpPackRework"
    ) else if /I "%%~nxD"=="%unbalanceMod%" (
      call :deployPrebuilt "%artifacts%\UnbalancePass" "%%~nxD" "UnbalancePass"
    ) else if /I "%%~nxD"=="%jammerMod%" (
      call :deployPrebuilt "%artifacts%\JammerOverhaul" "%%~nxD" "JammerOverhaul"
    ) else if /I "%%~nxD"=="%debugMod%" (
      call :deployPrebuilt "%artifacts%\DebugMenu" "%%~nxD" "DebugMenu"
    ) else (
      call :deployMod "%%~fD" "%%~nxD"
    )
    if errorlevel 8 goto :copyFailed
    set "deployed=1"
  )
)

if not defined deployed (
  echo No mod folders with a hellforge-mod.json file were found.
  exit /b 0
)

echo Mods deployed to "%destination%".
exit /b 0

:buildPackage
if not exist "%~dp0%~1\hellforge-mod.json" exit /b 0
if exist "%~dp0%~1\hellforge-mod.json\" exit /b 0
echo Building "%~1"...
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0..\..\scripts\Build-Editor.ps1" %2
if errorlevel 1 exit /b %ERRORLEVEL%
if not exist "%~3" (
  echo Expected mod DLL not found: "%~3". 1>&2
  exit /b 1
)
exit /b 0

:deployMod
robocopy "%~1" "%destination%\%~2" /E /XJ /R:2 /W:1
exit /b %ERRORLEVEL%

:deployJumpPack
set "target=%destination%\%~2"
robocopy "%~1" "%target%" hellforge-mod.json jump_pack_rework.dll icon.png CHANGELOG-*.md /R:2 /W:1
if errorlevel 8 exit /b %ERRORLEVEL%
robocopy "%~dp0..\.." "%target%" LICENSE /R:2 /W:1
if errorlevel 8 exit /b %ERRORLEVEL%
robocopy "%~1\src" "%target%\source\src" *.c *.h /E /XJ /R:2 /W:1 /XD test tests .*
if errorlevel 8 exit /b %ERRORLEVEL%
goto :cleanPackage

:deployPrebuilt
set "target=%destination%\%~2"
if /I "%~3"=="UnbalancePass" (
  call :backupUnbalanceStats
  if errorlevel 8 exit /b 8
)
robocopy "%~1" "%target%" /E /XJ /R:2 /W:1 /XD test tests .* /XF *.pdb *.obj *.lib *.exp *.html thumbnail.png
if errorlevel 8 exit /b %ERRORLEVEL%

:cleanPackage
rem Preserve development files from older full-folder deployments outside mods.
for %%B in ("%destination%\..\HellForge-mod-deploy-backups\%~3-%RANDOM%-%RANDOM%") do set "backup=%%~fB"
for %%G in ("%target%\src" "%target%\test" "%target%\tests" "%target%\.tests" "%target%\icon.html" "%target%\thumbnail.html" "%target%\thumbnail.png" "%target%\*.pdb" "%target%\*.obj" "%target%\*.lib" "%target%\*.exp") do (
  if exist "%%~fG" (
    if not exist "%backup%\" mkdir "%backup%" || exit /b 8
    move /Y "%%~fG" "%backup%\" >nul || exit /b 8
  )
)
if exist "%target%\source\shared-menu\test\" (
  mkdir "%backup%\source\shared-menu" || exit /b 8
  move /Y "%target%\source\shared-menu\test" "%backup%\source\shared-menu\" >nul || exit /b 8
)
exit /b 0

:backupUnbalanceStats
rem The loader reads the legacy file before the DLL can apply or release live changes.
for %%T in ("%target%") do for %%S in ("%~dp0%unbalanceMod%") do if /I "%%~fT"=="%%~fS" (
  echo Refusing to deploy UnBalance Pass over its source. 1>&2
  exit /b 8
)
for %%B in ("%destination%\..\HellForge-mod-deploy-backups\UnbalancePass-%RANDOM%-%RANDOM%") do set "backup=%%~fB"
for %%G in ("hellforge-stats.json" "hellforge-stats.json.ingame.tmp") do (
  if exist "%target%\%%~G" (
    if not exist "%backup%\" mkdir "%backup%" || exit /b 8
    move /Y "%target%\%%~G" "%backup%\" >nul || exit /b 8
    echo Saved "%%~G" to "%backup%".
  )
)
exit /b 0

:buildFailed
set "buildResult=%ERRORLEVEL%"
echo Mod build failed with exit code %buildResult%. No mods were deployed. 1>&2
exit /b %buildResult%

:copyFailed
set "copyResult=%ERRORLEVEL%"
echo Mod deployment failed with exit code %copyResult%. 1>&2
exit /b %copyResult%
