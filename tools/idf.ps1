# Runs ESP-IDF's idf.py from its own folder in D:\Github\Tools, for example:
#   tools\idf.ps1 build        tools\idf.ps1 -p COM16 -b 2000000 flash
# For a board whose chip is revision 1.x: tools\idf.ps1 rev1 build. Each has its own folder, build-rev3 or build-rev1
$env:IDF_PATH = 'D:\Github\Tools\esp-idf-6.1.1'
$env:IDF_TOOLS_PATH = 'D:\Github\Tools\espressif'
$env:PYTHONPATH = ''
$env:MSYSTEM = ''
$env:IDF_CCACHE_ENABLE = '1'
$t = "$env:IDF_TOOLS_PATH\tools"
$dirs = @('riscv32-esp-elf', 'cmake', 'ninja', 'idf-exe', 'ccache', 'esp-rom-elfs') | ForEach-Object {
    Get-ChildItem "$t\$_" -Recurse -Include cmake.exe, ninja.exe, idf.py.exe, ccache.exe, riscv32-esp-elf-gcc.exe | ForEach-Object DirectoryName
} | Select-Object -Unique
$py = "$env:IDF_TOOLS_PATH\python_env\idf6.1_py3.11_env\Scripts"
$env:PATH = (($dirs + $py) -join ';') + ';' + $env:PATH
$env:ESP_ROM_ELF_DIR = (Get-ChildItem "$t\esp-rom-elfs" -Directory | Select-Object -Last 1).FullName + '\'
$env:IDF_PYTHON_ENV_PATH = Split-Path $py
$env:ESP_IDF_VERSION = '6.1'
$root = Split-Path $PSScriptRoot
$rev = 'rev3'
if ($args[0] -in 'rev1', 'rev3') { $rev, $args = $args }
$args = @($args)
$out = "$root\build-$rev"
if ($args[0] -eq 'ninja') { ninja -C $out -k 0 all; exit $LASTEXITCODE }   # quicker, and shows all errors
& "$py\python.exe" "$env:IDF_PATH\tools\idf.py" -C $root -B $out -D "SDKCONFIG=$out/sdkconfig" -D "SDKCONFIG_DEFAULTS=$root/sdkconfig.defaults;$root/chip/$rev.defaults" @args
exit $LASTEXITCODE
