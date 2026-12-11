param(
    [ValidateRange(1, 64)]
    [int]$Jobs = 6
)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
$project = Split-Path -Parent $PSScriptRoot

Push-Location -LiteralPath $project
try {
    cmake -S third_party/PS2Recomp-0.4 -B build/ps2recomp -G Ninja `
        -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=Release `
        -DPS2X_BUILD_RUNTIME=OFF -DPS2X_BUILD_TEST=OFF -DPS2X_BUILD_STUDIO=OFF
    cmake --build build/ps2recomp --target ps2_analyzer ps2_recomp --parallel $Jobs
    New-Item -ItemType Directory -Force -Path reports,build/ee-lift | Out-Null
    & ./build/ps2recomp/ps2xAnalyzer/ps2_analyzer.exe extracted/SLES_509.22 reports/analyzer-sles-50922.toml > reports/ps2-analyzer.log
    & ./build/ps2recomp/ps2xRecomp/ps2_recomp.exe tools/sles-50922.toml > reports/ps2-recomp.log
    python tools/split_ee.py
    python tools/verify_ee.py
    python tools/audit_ee_flow.py
    python tools/extract_vu_mpg.py
    python tools/lift_vu.py
    cmake -S . -B build/ee -G Ninja -DCMAKE_CXX_COMPILER=clang++
    cmake --build build/ee --target dawn_ee_objects dawn_vu dawn_ee_mmio --parallel $Jobs 2>&1 | Tee-Object -FilePath reports/ee-build.log
} finally {
    Pop-Location
}

