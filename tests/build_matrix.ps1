param([Parameter(Mandatory)][string]$WorkTree,[Parameter(Mandatory)][string]$Result)
$ErrorActionPreference='Stop'
$project=(Resolve-Path -LiteralPath $WorkTree).Path
$source=(Resolve-Path (Join-Path $PSScriptRoot '..')).Path
if($project -eq $source) {throw 'Use a separate copy for clean build outputs'}
$sln=Join-Path $project 'SimpleGame.sln'
if(-not (Test-Path -LiteralPath $sln)) {throw 'SimpleGame.sln missing from build tree'}
$finder=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$msbuild=& $finder -latest -version '[18.0,19.0)' -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -find 'MSBuild\Current\Bin\amd64\MSBuild.exe' | Select-Object -First 1
if(-not $msbuild) {throw 'MSBuild and the project v145 toolset are required'}
$out=New-Item -ItemType Directory -Path $Result -ErrorAction Stop
$rows=@()
foreach($config in 'Release','Debug') {
    foreach($arch in 'x86','x64') {
        $log=Join-Path $out.FullName "$config-$arch.log"
        $timer=[Diagnostics.Stopwatch]::StartNew()
        & $msbuild $sln /t:Rebuild "/p:Configuration=$config" "/p:Platform=$arch" /p:PreferredToolArchitecture=x64 /m /nr:false /v:minimal *> $log
        $rows += [pscustomobject]@{config=$config;platform=$arch;rc=$LASTEXITCODE;seconds=$timer.Elapsed.TotalSeconds;log=$log}
        ConvertTo-Json -InputObject $rows | Set-Content -Encoding UTF8 (Join-Path $out.FullName 'builds.json')
    }
}
if(@($rows | Where-Object rc -ne 0).Count) {exit 1}
