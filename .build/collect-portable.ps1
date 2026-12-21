[CmdletBinding(PositionalBinding=$false)]
param (
    [string] $VcpkgInstalledDir = 'C:\vcpkg\installed\x64-windows-dynamic-boost-static'
)

# The CI and the release workflow call this script, so that both make the same portable bundle in dist\scantailor-universal.
$ErrorActionPreference = 'Stop'

$repoRoot = (Resolve-Path "$PSScriptRoot\..").Path
Push-Location $repoRoot
try {
    $out = Join-Path $repoRoot "dist\scantailor-universal"
    # A second run on a local PC must not keep files of an older build in the bundle.
    if (Test-Path $out) { Remove-Item -Recurse -Force $out }
    New-Item -ItemType Directory -Force -Path $out | Out-Null
    $exes = Get-ChildItem -Path build -Recurse -Filter *.exe |
            Where-Object { $_.FullName -notmatch '\\(tests?|CMakeFiles)\\' -and $_.Name -notmatch '^(test|.*_tests?)' }
    if (-not $exes) { throw "No executables found in build tree" }
    $exes | ForEach-Object { Write-Host "exe: $($_.FullName)"; Copy-Item $_.FullName $out }
    Copy-Item (Join-Path $VcpkgInstalledDir "bin\*.dll") $out
    Get-ChildItem -Path build -Recurse -Filter *.dll |
        Where-Object { $_.FullName -notmatch '\\CMakeFiles\\' } |
        ForEach-Object { Copy-Item $_.FullName $out -Force }
    Get-ChildItem -Path build -Recurse -Filter *.qm | ForEach-Object { Copy-Item $_.FullName $out -Force }
    $windeployqt = Join-Path $env:QT_ROOT_DIR "bin\windeployqt.exe"
    Get-ChildItem $out -Filter *.exe | ForEach-Object {
        & $windeployqt --release --no-compiler-runtime --dir $out $_.FullName
        if ($LastExitCode -ne 0) { throw "windeployqt failed for $($_.Name)" }
    }
    # The bundle must start on a PC without the Visual C++ Redistributable, so it carries the CRT and OpenMP DLLs.
    $ccFiles = @(Get-ChildItem (Join-Path $repoRoot "build\CMakeFiles\*\CMakeCXXCompiler.cmake") -ErrorAction SilentlyContinue)
    if ($ccFiles.Count -ne 1) { throw "Expected one build\CMakeFiles\<version>\CMakeCXXCompiler.cmake, found $($ccFiles.Count)" }
    $ccFile = $ccFiles[0]
    # The Visual Studio generator keeps the compiler path in this file, not in CMakeCache.txt.
    $m = Select-String -LiteralPath $ccFile.FullName -Pattern 'set\(CMAKE_CXX_COMPILER "([^"]+)"\)' | Select-Object -First 1
    $cl = if ($m) { $m.Matches[0].Groups[1].Value -replace '/', '\' } else { '' }
    if (-not $cl -or $cl -notmatch '^(.+\\VC)\\Tools\\MSVC\\(\d+\.\d+)[^\\]*\\') { throw "MSVC compiler path not found in $($ccFile.FullName): '$cl'" }
    $vcRoot = $Matches[1]
    $toolset = [version]$Matches[2]
    Write-Host "Compiler: $cl (toolset $toolset)"
    # Take the redist of the same Visual Studio instance, because an older msvcp140.dll can crash the exe files.
    $redist = Get-ChildItem "$vcRoot\Redist\MSVC" -Directory -ErrorAction SilentlyContinue |
              Where-Object { $_.Name -match '^\d+(\.\d+){1,3}$' } |
              Sort-Object { [version]$_.Name } -Descending | Select-Object -First 1
    if (-not $redist) { throw "No MSVC redist folder under $vcRoot\Redist\MSVC" }
    $redistVer = [version]$redist.Name
    if ($redistVer.Major -lt $toolset.Major -or ($redistVer.Major -eq $toolset.Major -and $redistVer.Minor -lt $toolset.Minor)) {
        throw "MSVC redist $redistVer is older than the toolset $toolset"
    }
    Write-Host "MSVC redist: $($redist.FullName)"
    Get-ChildItem "$($redist.FullName)\x64" -Directory |
        Where-Object { $_.Name -match '^Microsoft\.VC\d+\.(CRT|OpenMP)$' } |
        ForEach-Object { Copy-Item "$($_.FullName)\*.dll" $out -Force }
    foreach ($dll in 'msvcp140.dll', 'vcruntime140.dll', 'vcruntime140_1.dll', 'vcomp140.dll') {
        if (-not (Test-Path (Join-Path $out $dll))) { throw "$dll is missing in the bundle" }
    }
    # The runner has the redist in System32, so only this check shows a runtime DLL that the bundle does not carry.
    $dumpbin = Join-Path (Split-Path $cl) 'dumpbin.exe'
    if (-not (Test-Path $dumpbin)) { throw "dumpbin.exe not found next to $cl" }
    foreach ($exe in Get-ChildItem $out -Filter *.exe) {
        $out_lines = & $dumpbin /nologo /dependents $exe.FullName
        if ($LastExitCode -ne 0) { throw "dumpbin failed for $($exe.Name) with code $LastExitCode" }
        $deps = $out_lines | Where-Object { $_ -match '^\s+(msvcp|vcruntime|vcomp|concrt)\S*\.dll\s*$' } | ForEach-Object { $_.Trim() }
        foreach ($dep in $deps) {
            if (-not (Test-Path (Join-Path $out $dep))) { throw "$($exe.Name) needs $dep, which is missing in the bundle" }
        }
    }
    Get-ChildItem $out | Select-Object Name, Length | Format-Table -AutoSize

    $cli = Get-ChildItem $out -Filter *cli*.exe | Select-Object -First 1
    if (-not $cli) { throw "CLI executable not found in bundle" }
    & $cli.FullName --help
    Write-Host "CLI exit code: $LastExitCode"
    if ($LastExitCode -ne 0) { throw "CLI --help exited with code $LastExitCode" }
}
finally {
    Pop-Location
}
