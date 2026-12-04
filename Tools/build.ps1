# RogueVania 构建包装脚本（本机 UBA 故障的绕行方案）
#
# 背景：2026-12-04 起，本机 UBA（Unreal Build Accelerator）拉起的 cl.exe / link.exe
# 会随机以 exit code 5（访问被拒）失败，且没有任何诊断输出；用同一份 .rsp 手动调用
# 则完全正常。这个脚本的做法是：先正常跑 UBT，失败时把报错里出现的编译器/链接器
# 命令行抓出来手动执行一遍，然后再让 UBT 复核，通常一两轮就能过。
#
# 用法（必须在提权/沙箱外的 shell 里跑）：
#   pwsh -File Tools\build.ps1
param(
    [int]$MaxRounds = 6,
    [int]$ParallelActions = 1
)

$ErrorActionPreference = 'Stop'

$engine = 'G:\Epic\EpicApps\UE_5.8'
$proj = 'G:\Epic\UnrealProjects\RogueVania\RogueVania.uproject'
$buildBat = Join-Path $engine 'Engine\Build\BatchFiles\Build.bat'
$workDir = Join-Path $engine 'Engine\Source'

$buildArgs = @(
    'RogueVaniaEditor', 'Win64', 'Development',
    "-Project=$proj",
    '-WaitMutex', '-NoUBA', '-UBANoDetour',
    "-MaxParallelActions=$ParallelActions"
)

for ($round = 1; $round -le $MaxRounds; $round++) {
    $out = & $buildBat @buildArgs 2>&1 | Out-String

    if ($out -match 'Result: Succeeded') {
        "BUILD_OK round=$round"
        exit 0
    }

    $cmds = @()
    foreach ($line in $out.Split("`n")) {
        if ($line -match '([A-Za-z]:\\[^"]*?(?:cl|link)\.exe)\s+(@?"?[^"]*\.rsp"?)\s*$') {
            $cmds += ('{0}|{1}' -f $matches[1], $matches[2].Trim('"'))
        }
    }
    $cmds = $cmds | Select-Object -Unique

    if ($cmds.Count -eq 0) {
        "BUILD_FAILED_NO_RETRY round=$round"
        ($out.Split("`n") | Where-Object { $_ -match 'error|Result:' } | Select-Object -Last 12) -join "`n"
        exit 1
    }

    "round=$round retrying " + $cmds.Count + " action(s) by hand"
    Push-Location $workDir
    try {
        foreach ($c in $cmds) {
            $exe, $rsp = $c.Split('|', 2)
            & $exe "@$rsp" 2>&1 | Out-Null
            "  manual " + (Split-Path $exe -Leaf) + " " + (Split-Path $rsp -Leaf) + " -> exit $LASTEXITCODE"
        }
    }
    finally {
        Pop-Location
    }
}

"BUILD_GAVE_UP after $MaxRounds rounds"
exit 1
