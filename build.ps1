$ErrorActionPreference = 'Stop'

$ProjectRoot = Split-Path -Parent $MyInvocation.MyCommand.Path
$ToolsRoot = Join-Path $ProjectRoot 'tools'
$LlvmVersion = '20261202'
$LlvmZipName = 'llvm-mingw-20261202-ucrt-x86_64.zip'
$LlvmZip = Join-Path $ToolsRoot $LlvmZipName
$LlvmUrl = 'https://github.com/mstorsjo/llvm-mingw/releases/download/20261202/llvm-mingw-20261202-ucrt-x86_64.zip'
$LlvmSha256 = '89853ceeae5863c9e69b13576d0da910b586aff5b250a3a4c2951cd71b497158'
$LlvmDirectory = Join-Path $ToolsRoot 'llvm-mingw'
$LlvmBin = Join-Path $LlvmDirectory 'llvm-mingw-20261202-ucrt-x86_64\bin'
$ClangExe = $null
$LldExe = $null
$PythonPackages = Join-Path $ToolsRoot 'python-packages'

New-Item -ItemType Directory -Force -Path $ToolsRoot, $LlvmDirectory | Out-Null

$PathClang = Get-Command clang -ErrorAction SilentlyContinue
$PathLld = Get-Command ld.lld -ErrorAction SilentlyContinue
if ($env:NOVA_CLANG -and $env:NOVA_LLD -and (Test-Path $env:NOVA_CLANG) -and (Test-Path $env:NOVA_LLD)) {
    $ClangExe = $env:NOVA_CLANG
    $LldExe = $env:NOVA_LLD
} elseif ($null -ne $PathClang -and $null -ne $PathLld) {
    $ClangExe = $PathClang.Source
    $LldExe = $PathLld.Source
} else {
    $ClangExe = Join-Path $LlvmBin 'clang.exe'
    $LldExe = Join-Path $LlvmBin 'ld.lld.exe'
}

if (-not (Test-Path $ClangExe) -or -not (Test-Path $LldExe)) {
    if (-not (Test-Path $LlvmZip)) {
        Write-Host "Downloading the pinned Clang/LLD toolchain ($LlvmVersion)..."
        Invoke-WebRequest -Uri $LlvmUrl -OutFile $LlvmZip
    }

    $ActualHash = (Get-FileHash -LiteralPath $LlvmZip -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($ActualHash -ne $LlvmSha256) {
        throw "The compiler download checksum did not match. Remove '$LlvmZip' and try again."
    }

    Expand-Archive -LiteralPath $LlvmZip -DestinationPath $LlvmDirectory -Force
}

$PythonCommand = Get-Command python -ErrorAction SilentlyContinue
if ($null -eq $PythonCommand) {
    throw 'Python 3 is required. Install Python 3.10 or newer, then run this script again.'
}

if (-not (Test-Path (Join-Path $PythonPackages 'pycdlib'))) {
    Write-Host 'Preparing the ISO writer...'
    & $PythonCommand.Source -m pip install --disable-pip-version-check --no-warn-script-location --target $PythonPackages pycdlib==1.14.0
    if ($LASTEXITCODE -ne 0) {
        throw 'Could not install PyCdlib. Check your internet connection and try again.'
    }
}

$BuildDirectory = Join-Path $ProjectRoot 'build'
$IsoRoot = Join-Path $BuildDirectory 'iso_root'
New-Item -ItemType Directory -Force -Path $BuildDirectory | Out-Null
if (Test-Path $IsoRoot) {
    Remove-Item -LiteralPath $IsoRoot -Recurse -Force
}
New-Item -ItemType Directory -Force -Path (Join-Path $IsoRoot 'boot\limine'), (Join-Path $IsoRoot 'EFI\BOOT') | Out-Null

Push-Location $ProjectRoot
try {
    $CommonCompileArgs = @(
        '--target=x86_64-unknown-none-elf', '-std=gnu11', '-O2', '-Wall', '-Wextra',
        '-ffreestanding', '-fno-builtin', '-fno-stack-protector', '-fno-pic', '-fno-pie',
        '-fno-asynchronous-unwind-tables', '-fno-unwind-tables', '-fno-common',
        '-fno-strict-aliasing', '-ffunction-sections', '-fdata-sections', '-mno-red-zone',
        # Do not emit SIMD instructions before the kernel has initialized the FPU state.
        '-mcmodel=kernel', '-mno-sse', '-mno-sse2', '-mno-mmx', '-msoft-float',
        '-fno-vectorize', '-fno-slp-vectorize', '-nostdinc', '-Iinclude'
    )
    $ObjectFiles = @()
    Write-Host 'Compiling the kernel, display server, and PCI inventory...'
    foreach ($SourceFile in @('src/kernel.c', 'src/display_server.c', 'src/pci.c')) {
        $ObjectFile = Join-Path $BuildDirectory ([System.IO.Path]::GetFileNameWithoutExtension($SourceFile) + '.o')
        $CompileArgs = $CommonCompileArgs + @('-c', $SourceFile, '-o', $ObjectFile)
        & $ClangExe @CompileArgs
        if ($LASTEXITCODE -ne 0) {
            throw "Compilation failed for '$SourceFile'."
        }
        $ObjectFiles += $ObjectFile
    }

    $LinkArgs = @(
        '-m', 'elf_x86_64', '--build-id=sha1', '-z', 'max-page-size=0x1000',
        '-z', 'noexecstack', '--gc-sections', '-T', 'src/linker.ld'
    )
    $LinkArgs += $ObjectFiles
    $LinkArgs += @('-o', 'build/kernel.elf')
    Write-Host 'Linking the kernel...'
    & $LldExe @LinkArgs
    if ($LASTEXITCODE -ne 0) {
        throw 'Kernel linking failed.'
    }

    Copy-Item 'build/kernel.elf' (Join-Path $IsoRoot 'boot\kernel.elf') -Force
    Copy-Item 'limine.conf' (Join-Path $IsoRoot 'boot\limine\limine.conf') -Force
    Copy-Item 'third_party\limine-uefi-cd.bin' (Join-Path $IsoRoot 'boot\limine\limine-uefi-cd.bin') -Force
    Copy-Item 'third_party\BOOTX64.EFI' (Join-Path $IsoRoot 'EFI\BOOT\BOOTX64.EFI') -Force

    $env:PYTHONPATH = $PythonPackages
    Write-Host 'Creating the UEFI boot image...'
    & $PythonCommand.Source 'make_iso.py' 'build\iso_root' 'NovaOS.iso'
    if ($LASTEXITCODE -ne 0) {
        throw 'ISO creation failed.'
    }

    Write-Host "Done. Run '$ProjectRoot\NovaOS.iso' in VirtualBox with EFI enabled."
}
finally {
    Pop-Location
}
