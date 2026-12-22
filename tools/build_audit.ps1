# Run from PowerShell after compiling in Arduino IDE; no changes to project/toolchain.
param([string]$Elf,[string]$Map,[string]$ToolDir)
$ErrorActionPreference = 'Stop'
if (-not $Elf) {
    $Elf = (Get-ChildItem "$env:LOCALAPPDATA\Temp\arduino\sketches" -Recurse -File -Filter 'esp32-c6-ch375-printserver.ino.elf' |
        Sort-Object LastWriteTime -Descending | Select-Object -First 1).FullName
}
if (-not $Elf -or -not (Test-Path -LiteralPath $Elf)) { throw 'Specify -Elf with the exact path from verbose Arduino build output.' }
$Elf = (Resolve-Path -LiteralPath $Elf).Path
if (-not $ToolDir) {
    $nm = Get-ChildItem "$env:LOCALAPPDATA\Arduino15\packages\esp32\tools" -Recurse -File -Filter 'riscv32-esp-elf-nm.exe' |
        Sort-Object LastWriteTime -Descending | Select-Object -First 1
    if (-not $nm) { throw 'Specify -ToolDir with the RISC-V toolchain bin directory.' }
    $ToolDir = $nm.DirectoryName
}
if (-not $Map) { $Map = [IO.Path]::ChangeExtension($Elf,'.map') }
Write-Host "ELF: $Elf"
Write-Host "Tools: $ToolDir"
& (Join-Path $ToolDir 'riscv32-esp-elf-size.exe') -A $Elf
Write-Host 'Largest defined symbols (hex size):'
& (Join-Path $ToolDir 'riscv32-esp-elf-nm.exe') -S --size-sort --radix=x --defined-only -C $Elf | Select-Object -Last 100
if (Test-Path -LiteralPath $Map) { Write-Host "Link map: $Map" } else { Write-Warning 'Map not found. Specify -Map from verbose build output.' }
