param(
    [ValidateSet("all", "obs-32", "obs-33")]
    [string]$Target = "all",
    [switch]$Install
)

$ErrorActionPreference = "Stop"

$PluginDir = $PSScriptRoot
$RepoRoot  = Split-Path -Parent $PluginDir
$WorkspaceRoot = Split-Path -Parent $RepoRoot
$SiblingDev = Join-Path $WorkspaceRoot "dev"

function Resolve-SdkPath {
    param([string]$RelativeName)
    $local = Join-Path $RepoRoot $RelativeName
    if (Test-Path $local) { return $local }
    $sibling = Join-Path $SiblingDev $RelativeName
    if (Test-Path $sibling) { return $sibling }
    return $null
}

function Find-VsDevCmd {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (-not (Test-Path $vswhere)) {
        throw "vswhere.exe not found. Please install Visual Studio 2022 or Build Tools."
    }
    $vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $vsPath) {
        throw "Visual Studio C++ x64 build tools not found."
    }
    $devCmd = Join-Path $vsPath "Common7\Tools\VsDevCmd.bat"
    if (-not (Test-Path $devCmd)) {
        throw "VsDevCmd.bat not found at $devCmd"
    }
    return $devCmd
}

function Build-ObsTarget {
    param(
        [string]$Name,
        [string]$ObsSourceDir,
        [string]$ObsDllPath,
        [string]$VsDevCmd
    )

    if (-not $ObsSourceDir -or -not (Test-Path $ObsSourceDir)) {
        throw "[$Name] OBS source headers not found."
    }
    if (-not $ObsDllPath -or -not (Test-Path $ObsDllPath)) {
        throw "[$Name] obs.dll not found at: $ObsDllPath"
    }

    $BuildDir = Join-Path $PluginDir "build\$Name"
    $DistDir  = Join-Path $RepoRoot "dist\$Name"
    New-Item -ItemType Directory -Force -Path $BuildDir | Out-Null
    New-Item -ItemType Directory -Force -Path "$DistDir\obs-plugins\64bit" | Out-Null
    New-Item -ItemType Directory -Force -Path "$DistDir\data\obs-plugins\obs-snow\locale" | Out-Null

    $LibObsInclude = Join-Path $ObsSourceDir "libobs"
    $LocalInclude  = Join-Path $PluginDir "include"
    $SrcMain       = Join-Path $PluginDir "src\plugin-main.c"
    $SrcSnow       = Join-Path $PluginDir "src\snow-source.c"
    $OutDll        = Join-Path $BuildDir "obs-snow.dll"
    $ObsDef        = Join-Path $BuildDir "obs.def"
    $ObsLib        = Join-Path $BuildDir "obs.lib"
    $ExportsTxt    = Join-Path $BuildDir "obs_exports.txt"
    $BatFile       = Join-Path $BuildDir "do_build.bat"

    $batContent = @"
@echo off
call "$VsDevCmd" -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b 1

dumpbin /exports "$ObsDllPath" > "$ExportsTxt"
if errorlevel 1 exit /b 1

powershell -NoProfile -Command "`$lines = Get-Content '$ExportsTxt'; `$exports = @('LIBRARY obs', 'EXPORTS'); foreach (`$l in `$lines) { if (`$l -match '^\s*\d+\s+[0-9A-F]+\s+[0-9A-F]+\s+(\S+)') { `$exports += '    ' + `$matches[1] } }; Set-Content -Path '$ObsDef' -Value `$exports -Encoding ASCII"
if errorlevel 1 exit /b 1

lib /def:"$ObsDef" /out:"$ObsLib" /machine:x64 >nul
if errorlevel 1 exit /b 1

cl /nologo /O2 /MD /W3 /WX /utf-8 /std:c11 /D_CRT_SECURE_NO_WARNINGS /I"$LocalInclude" /I"$LibObsInclude" /Fo"$BuildDir\\" /Fe"$OutDll" "$SrcMain" "$SrcSnow" /link /DLL "$ObsLib"
if errorlevel 1 exit /b 1
"@

    Set-Content -Path $BatFile -Value $batContent -Encoding ASCII
    Write-Host "=== Building obs-snow for $Name ===" -ForegroundColor Cyan
    & cmd.exe /c "`"$BatFile`""
    if ($LASTEXITCODE -ne 0) {
        throw "[$Name] Build failed with exit code $LASTEXITCODE"
    }

    Copy-Item -Path $OutDll -Destination "$DistDir\obs-plugins\64bit\obs-snow.dll" -Force
    Copy-Item -Path (Join-Path $PluginDir "data\locale\*.ini") -Destination "$DistDir\data\obs-plugins\obs-snow\locale\" -Force
    Write-Host "[$Name] Staged -> $DistDir" -ForegroundColor Green
}

$VsDevCmd = Find-VsDevCmd

$TargetsToBuild = @()
if ($Target -eq "all" -or $Target -eq "obs-32") {
    $TargetsToBuild += @{
        Name = "obs-32"
        Src  = Resolve-SdkPath "obs-studio"
        Dll  = Join-Path $WorkspaceRoot "bin\64bit\obs.dll"
    }
}
if ($Target -eq "all" -or $Target -eq "obs-33") {
    $obs33Dir = Resolve-SdkPath "obs-33"
    $TargetsToBuild += @{
        Name = "obs-33"
        Src  = Resolve-SdkPath "obs-studio-33"
        Dll  = if ($obs33Dir) { Join-Path $obs33Dir "bin\64bit\obs.dll" } else { $null }
    }
}

foreach ($t in $TargetsToBuild) {
    Build-ObsTarget -Name $t.Name -ObsSourceDir $t.Src -ObsDllPath $t.Dll -VsDevCmd $VsDevCmd
}

if ($Install) {
    $obs32Dist = Join-Path $RepoRoot "dist\obs-32"
    if (Test-Path "$obs32Dist\obs-plugins\64bit\obs-snow.dll") {
        $destBin  = Join-Path $WorkspaceRoot "obs-plugins\64bit"
        $destData = Join-Path $WorkspaceRoot "data\obs-plugins\obs-snow\locale"
        New-Item -ItemType Directory -Force -Path $destBin | Out-Null
        New-Item -ItemType Directory -Force -Path $destData | Out-Null
        Copy-Item -Path "$obs32Dist\obs-plugins\64bit\obs-snow.dll" -Destination $destBin -Force
        Copy-Item -Path "$obs32Dist\data\obs-plugins\obs-snow\locale\*.ini" -Destination $destData -Force
        Write-Host "Installed obs-32 plugin to $WorkspaceRoot" -ForegroundColor Yellow
    }
}
