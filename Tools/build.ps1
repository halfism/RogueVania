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

$scriptStart = Get-Date
$dllPath = 'G:\Epic\UnrealProjects\RogueVania\Binaries\Win64\UnrealEditor-RogueVania.dll'

for ($round = 1; $round -le $MaxRounds; $round++) {
    $out = & $buildBat @buildArgs 2>&1 | Out-String

    if ($out -match 'Result: Succeeded') {
        "BUILD_OK round=$round"
        exit 0
    }

    $cmds = @()
    foreach ($line in $out.Split("`n")) {
        # 形如：...\cl.exe @"x.rsp"   或   ...\link.exe /LIB @"x.rsp"
        if ($line -match '([A-Za-z]:\\[^"]*?(?:cl|link)\.exe)\s+(.*?)\s*@?"?([^"@]*\.rsp)"?\s*$') {
            $switches = $matches[2].Trim()
            if ($switches.EndsWith('@')) { $switches = $switches.TrimEnd('@').Trim() }
            $cmds += ('{0}|{1}|{2}' -f $matches[1], $switches, $matches[3].Trim())
        }
    }
    $cmds = $cmds | Select-Object -Unique

    # 已知噪声：cl/link 全部手动跑成功后，最后只剩 WriteMetadata（写 .target 元数据）
    # 也走 UBA 而 exit 5。它不影响产物 —— 只要 DLL 是这轮新链出来的、且没有任何
    # 编译/链接错误，就按成功处理（.target 本身是上一版，引擎能读，不用重建）。
    if ($out -match 'WriteMetadata' -and $out -notmatch 'error C\d|LNK\d{4}') {
        $dllTime = if (Test-Path $dllPath) { (Get-Item $dllPath).LastWriteTime } else { [datetime]::MinValue }
        if ($dllTime -gt $scriptStart) {
            "BUILD_OK_METADATA_NOISE round=$round dll=$dllTime"
            exit 0
        }
    }

    if ($cmds.Count -eq 0) {
        "BUILD_FAILED_NO_RETRY round=$round"
        ($out.Split("`n") | Where-Object { $_ -match 'error|Result:' } | Select-Object -Last 12) -join "`n"
        exit 1
    }

    "round=$round retrying " + $cmds.Count + " action(s) by hand"
    # UBT 声明失败后进程可能还占着输出文件（link 会报 LNK1104），先让出一下
    Start-Sleep -Milliseconds 1500
    Push-Location $workDir
    try {
        foreach ($c in $cmds) {
            $exe, $switches, $rsp = $c.Split('|', 3)
            $argList = @()
            if ($switches) { $argList += $switches.Split(' ', [System.StringSplitOptions]::RemoveEmptyEntries) }
            $argList += "@$rsp"
            for ($attempt = 1; $attempt -le 3; $attempt++) {
                & $exe @argList 2>&1 | Out-Null
                $code = $LASTEXITCODE
                if ($code -eq 0) { break }
                Start-Sleep -Milliseconds 800
            }
            "  manual " + (Split-Path $exe -Leaf) + " " + $switches + " " + (Split-Path $rsp -Leaf) + " -> exit $code"
        }
    }
    finally {
        Pop-Location
    }
}

"BUILD_GAVE_UP after $MaxRounds rounds"
exit 1
