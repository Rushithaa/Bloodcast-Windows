# Installs what a Windows build of Bloodcast needs: the C++ build tools, LLVM and Blood. Run it as an administrator.
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$tools = Join-Path $HOME 'tools'
New-Item -ItemType Directory -Force "$tools\bin" | Out-Null

$vc = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\2022"
if (-not (Get-ChildItem "$vc\*\VC\Tools\MSVC" -ErrorAction SilentlyContinue)) {
    Invoke-WebRequest https://aka.ms/vs/17/release/vs_buildtools.exe -OutFile "$tools\vs_buildtools.exe"
    $p = Start-Process "$tools\vs_buildtools.exe" -Wait -PassThru -ArgumentList '--quiet --wait --norestart --nocache --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended'
    if ($p.ExitCode -notin 0, 3010) { throw "Visual Studio Build Tools: $($p.ExitCode)" }
}

if (-not (Test-Path "$tools\llvm\bin\lld-link.exe")) {
    Invoke-WebRequest https://github.com/llvm/llvm-project/releases/download/llvmorg-20.1.8/LLVM-20.1.8-win64.exe -OutFile "$tools\llvm.exe"
    Start-Process "$tools\llvm.exe" -Wait -ArgumentList "/S /D=$tools\llvm"
}

if (-not (Test-Path "$tools\bin\blood.exe")) {
    $zip = "$tools\blood.zip"
    Invoke-WebRequest https://github.com/anomalyco/blood/releases/download/v0.0.23/blood-0.0.23-windows-x86_64.zip -OutFile $zip
    if ((Get-FileHash $zip).Hash -ne '5db3eb5c56217271f373b0000e5e6f8943a2eb22bf043af9d9da8aa95a2869dc') { throw 'blood.zip is not the one expected' }
    Expand-Archive $zip "$tools\blood" -Force
    $exe = Get-ChildItem "$tools\blood" -Recurse -Filter blood.exe | Select-Object -First 1
    Copy-Item "$($exe.Directory.FullName)\*" "$tools\bin" -Recurse -Force
    # Blood looks for its standard library in `share`, beside the folder of the program.
    Copy-Item "$($exe.Directory.Parent.FullName)\share" $tools -Recurse -Force
}
Write-Output "Put $tools\llvm\bin and $tools\bin first in PATH, then run: blood build -o bloodcast.exe"
