# Install the SiFli SDK v2.5.2 into .toolchain\sifli (docs/DEVELOPMENT.md). Re-runnable. Keep this file ASCII:
# Windows PowerShell 5.1 reads BOM-less files as ANSI. The SDK's own installer is PowerShell-only on Windows;
# Tools/setup.sh does every other part and calls this one for "sifli".
#   powershell -ExecutionPolicy Bypass -File Tools\setup.ps1 [-Toolchain D:\elsewhere\.toolchain]
param([string]$Toolchain)
$ErrorActionPreference = 'Stop'
$Repo = Split-Path -Parent $PSScriptRoot
if (-not $Toolchain) { $Toolchain = if ($env:OPENRIDE_TOOLCHAIN) { $env:OPENRIDE_TOOLCHAIN } else { "$Repo\.toolchain" } }
$S = "$Toolchain\sifli"
$Sdk = "$S\SiFli-SDK"
$Commit = '99eaaa974101ae3a4bb38e258b13938905896a02'   # release/v2.5, v2.5.2 (FIRMWARE section 1)
New-Item -ItemType Directory -Force $S | Out-Null
if (-not (Get-Command uv -ErrorAction SilentlyContinue)) {
    $uv = Get-ChildItem "$Toolchain\uv\uv.exe" -ErrorAction SilentlyContinue
    if (-not $uv) { throw 'uv is needed by the SDK installer: run Tools/setup.sh host first, or install uv from https://docs.astral.sh/uv/' }
    $env:PATH = "$Toolchain\uv;$env:PATH"
}

@'
# SiFli SDK environment (written by Tools/setup.ps1). Keep ASCII.
# Usage: . <toolchain>\sifli\env.ps1   (every new PowerShell window)
$T = Split-Path -Parent $MyInvocation.MyCommand.Path
$env:OPENRIDE_TOOLCHAIN     = Split-Path -Parent $T   # firmware/project/SConscript reads ant_key.txt there
$env:SIFLI_SDK_TOOLS_PATH   = "$T\tools"      # compilers, Python venv, Conan home
$env:UV_CACHE_DIR           = "$T\uv-cache"
$env:UV_PYTHON_INSTALL_DIR  = "$T\uv-python"
if (Test-Path "$env:SIFLI_SDK_TOOLS_PATH\sifli-sdk-env.json") {
    Push-Location "$T\SiFli-SDK"
    try { . .\export.ps1 } finally { Pop-Location }
}
'@ | Set-Content -Encoding ascii "$S\env.ps1"

function Invoke-Git { git @args; if ($LASTEXITCODE) { throw "git $args failed" } }
if (Test-Path "$Sdk\.git") { Invoke-Git -C $Sdk sparse-checkout disable }
else { Invoke-Git clone -q --filter=blob:none https://github.com/OpenSiFli/SiFli-SDK $Sdk }
Invoke-Git -C $Sdk checkout -q $Commit
Invoke-Git -C $Sdk submodule update -q --init --recursive

. "$S\env.ps1"
if (-not (Test-Path "$env:SIFLI_SDK_TOOLS_PATH\sifli-sdk-env.json")) {
    Push-Location $Sdk
    try { .\install.ps1; if ($LASTEXITCODE) { throw 'SiFli install.ps1 failed' } } finally { Pop-Location }
}
Write-Host "SiFli SDK ready. In every new PowerShell window: . $S\env.ps1"
