# ==============================================================================
# Red Alert 2: 2026 4K Hardware Ray-Traced Remake — Development Environment
# Usage:  . D:\Coding_projects\red-alert-2-rtx\tools\env.ps1
# ==============================================================================

# (Do not mutate caller's $ErrorActionPreference — native CLI tools write versions/info to stderr)

# --- Core Project & Toolchain Paths ---
$env:RA2R_REPO        = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$env:RA2R_DATA        = "D:\RA2-Graphics"
$env:RA2_STEAM_DIR    = "C:\Program Files (x86)\Steam\steamapps\common\Command & Conquer Red Alert II"
$env:BLENDER_EXE      = "C:\Users\USER\blender\blender-5.2.2-windows-x64\blender.exe"
$env:VULKAN_SDK       = "D:\VulkanSDK\1.4.370.0"
$env:VK_LAYER_PATH    = "D:\VulkanSDK\1.4.370.0\Bin"
$env:KTX_BIN          = "D:\RA2-Graphics\tools\KTX-Software\bin"
$env:GEN3D_DIR        = "D:\ZH-Graphics\tools\gen3d"
$env:RA2R_PYTHON      = "D:\RA2-Graphics\venv\Scripts\python.exe"
$env:RA2R_GPUQ_DB     = "D:\RA2-Graphics\cache\gpuq.db"

$env:FFMPEG_BIN       = "C:\Users\USER\Downloads\ffmpeg-2024-05-02-git-71669f2ad5-essentials_build\bin"
$env:FFMPEG_EXE       = Join-Path $env:FFMPEG_BIN "ffmpeg.exe"
$env:VS2022_INSTALL   = "C:\Program Files\Microsoft Visual Studio\2022\Community"
$env:VCPKG_DEFAULT_BINARY_CACHE = "D:\RA2-Graphics\cache\vcpkg"

$vcpkgCand = Join-Path $env:VS2022_INSTALL "VC\vcpkg"
if (Test-Path $vcpkgCand) {
    $env:VCPKG_ROOT = $vcpkgCand
}

# --- Redirect Temp & Blender Cache off C: onto D:\RA2-Graphics ---
$blenderTmp = Join-Path $env:RA2R_DATA "cache\blender_tmp"
if (-not (Test-Path $blenderTmp)) {
    New-Item -ItemType Directory -Force -Path $blenderTmp | Out-Null
}
if (-not (Test-Path $env:VCPKG_DEFAULT_BINARY_CACHE)) {
    New-Item -ItemType Directory -Force -Path $env:VCPKG_DEFAULT_BINARY_CACHE | Out-Null
}
$env:TEMP               = $blenderTmp
$env:TMP                = $blenderTmp
$env:BLENDER_USER_CACHE = $blenderTmp

# --- Prepend Required Tools to Process PATH (Idempotent) ---
$cmakeBin = Join-Path $env:VS2022_INSTALL "Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin"
$ninjaBin = Join-Path $env:VS2022_INSTALL "Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja"
$venvScripts = Split-Path -Parent $env:RA2R_PYTHON

$pathAdditions = @(
    (Join-Path $env:VULKAN_SDK "Bin"),
    $env:KTX_BIN,
    $cmakeBin,
    $ninjaBin,
    $env:FFMPEG_BIN,
    $venvScripts
)

$existingParts = @($env:PATH -split ";" | Where-Object { $_ -and $_.Trim() -ne "" })
$existingNorm  = @{}
foreach ($p in $existingParts) {
    $existingNorm[$p.TrimEnd('\').ToLowerInvariant()] = $true
}

$prepend = New-Object System.Collections.Generic.List[string]
foreach ($dir in $pathAdditions) {
    if ($dir -and (Test-Path $dir)) {
        $key = $dir.TrimEnd('\').ToLowerInvariant()
        if (-not $existingNorm.ContainsKey($key)) {
            $prepend.Add($dir)
            $existingNorm[$key] = $true
        }
    }
}
if ($prepend.Count -gt 0) {
    $env:PATH = ($prepend -join ";") + ";" + $env:PATH
}

# --- Helper: Enter Visual Studio 2022 x64 Native Developer Environment ---
function global:Enter-VS2022DevEnv {
    [CmdletBinding()]
    param(
        [string]$Arch = "amd64",
        [string]$HostArch = "amd64"
    )
    $vsPath = $env:VS2022_INSTALL
    if (-not (Test-Path $vsPath)) {
        throw "Visual Studio 2022 not found at: $vsPath"
    }

    $devShellDll = Join-Path $vsPath "Common7\Tools\Microsoft.VisualStudio.DevShell.dll"
    if (Test-Path $devShellDll) {
        Import-Module $devShellDll -ErrorAction Stop
        Enter-VsDevShell -VsInstallPath $vsPath -SkipAutomaticLocation -DevCmdArguments "-arch=$Arch -host_arch=$HostArch" | Out-Null
        return
    }

    $vcvars = Join-Path $vsPath "VC\Auxiliary\Build\vcvars64.bat"
    if (-not (Test-Path $vcvars)) {
        throw "Neither Microsoft.VisualStudio.DevShell.dll nor vcvars64.bat found under $vsPath"
    }
    $lines = cmd.exe /c "`"$vcvars`" >nul 2>&1 && set"
    foreach ($line in $lines) {
        $idx = $line.IndexOf('=')
        if ($idx -gt 0) {
            $name = $line.Substring(0, $idx)
            $val  = $line.Substring($idx + 1)
            Set-Item -Path "Env:$name" -Value $val
        }
    }
}

# --- Helper: Quick Environment Verification ---
function global:Test-RA2REnv {
    $checks = [ordered]@{
        RA2R_REPO          = $env:RA2R_REPO
        RA2R_DATA          = $env:RA2R_DATA
        RA2_STEAM_DIR      = $env:RA2_STEAM_DIR
        BLENDER_EXE        = $env:BLENDER_EXE
        VULKAN_SDK         = $env:VULKAN_SDK
        SLANGC             = (Join-Path $env:VULKAN_SDK "Bin\slangc.exe")
        GLSLANG            = (Join-Path $env:VULKAN_SDK "Bin\glslangValidator.exe")
        TOKTX              = (Join-Path $env:KTX_BIN "toktx.exe")
        GEN3D_DIR          = $env:GEN3D_DIR
        RA2R_PYTHON        = $env:RA2R_PYTHON
        FFMPEG_EXE         = $env:FFMPEG_EXE
        BLENDER_USER_CACHE = $env:BLENDER_USER_CACHE
    }
    $allOk = $true
    foreach ($k in $checks.Keys) {
        $p = $checks[$k]
        $ok = ($p -and (Test-Path $p))
        if (-not $ok) { $allOk = $false }
        Write-Host ("[{0}] {1,-18} = {2}" -f ($(if ($ok) { "OK" } else { "MISS" }), $k, $p))
    }
    return $allOk
}
