[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [ValidateSet('baseline-one-pass','positive-32-pass','negative-qemu64','r7-diagnostic-one-pass','irq0-stack-fix-positive-32-pass')]
    [string]$Candidate,
    [ValidateRange(60,1200)]
    [int]$RuntimeTimeoutSeconds = 600
)
$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..\..')).Path
$phaseRoot = $PSScriptRoot
$qacCli = 'E:\dev\QAC\src\GuideXOS.QAC.Cli\bin\Debug\net10.0-windows\GuideXOS.QAC.Cli.exe'
$qemu = 'C:\Program Files\qemu\qemu-system-x86_64.exe'
$ovmfCode = 'C:\Program Files\qemu\share\edk2-x86_64-code.fd'
$ovmfVarsTemplate = 'C:\Program Files\qemu\share\edk2-i386-vars.fd'
Import-Module (Join-Path $repoRoot 'scripts\qac-s22r10-uefi.psm1') -Force
function Write-Utf8Text { param([string]$Path,[string]$Text) [IO.File]::WriteAllText($Path,$Text,[Text.UTF8Encoding]::new($false)) }
function Write-JsonFile { param([string]$Path,$Value) Write-Utf8Text $Path ($Value | ConvertTo-Json -Depth 24) }
function Invoke-QacCli {
    param([string[]]$Arguments)
    $raw = @(& $script:qacCli @Arguments 2>&1)
    $code = $LASTEXITCODE
    [PSCustomObject]@{ ExitCode=$code; Text=(($raw | ForEach-Object { [string]$_ }) -join [Environment]::NewLine) }
}
function Get-OwnedReservationLine {
    param([string]$ListText,[int]$OwnerPid)
    foreach ($line in ($ListText -split '\r?\n')) {
        $record = [regex]::Match($line,'^\s*(?<id>[a-f0-9]{32})\s+\|\s+guideXOSServer\s+\|\s+acceptance\s+\|\s+(?<state>[A-Za-z]+)\s+\|\s+queue\s+(?<queue>\d+)\s+\|')
        if (-not $record.Success -or $line -notmatch "\(PID $OwnerPid\)\s+\|\s+owner Verified") { continue }
        $child = [regex]::Match($line,'child PID (?<pid>\d+)')
        return [PSCustomObject]@{
            Id=$record.Groups['id'].Value; State=$record.Groups['state'].Value
            QueuePosition=[int]$record.Groups['queue'].Value; OwnerPid=$OwnerPid
            ChildPid=if($child.Success){[int]$child.Groups['pid'].Value}else{0}; Text=$line
        }
    }
    return $null
}
function Get-SerialFreshText {
    param([string]$Path,[ref]$Offset)
    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) { return '' }
    $stream=$null
    try {
        $stream=[IO.FileStream]::new($Path,[IO.FileMode]::Open,[IO.FileAccess]::Read,([IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete))
        if($stream.Length -lt $Offset.Value){$Offset.Value=0}
        [void]$stream.Seek($Offset.Value,[IO.SeekOrigin]::Begin)
        $buffer=[byte[]]::new(8192);$builder=[Text.StringBuilder]::new()
        while(($count=$stream.Read($buffer,0,$buffer.Length))-gt 0){[void]$builder.Append([Text.Encoding]::UTF8.GetString($buffer,0,$count));$Offset.Value+=$count}
        return $builder.ToString()
    } finally { if($null -ne $stream){$stream.Dispose()} }
}
function Invoke-OwnedQmp {
    param([string]$ReservationId,[int]$ChildPid,[int]$OwnerPid,[int]$Port,$Client,[string]$Command,[hashtable]$Arguments)
    $list=Invoke-QacCli @('list')
    if($list.ExitCode -ne 0){throw "QAC list failed before QMP '$Command'."}
    $owned=Get-OwnedReservationLine $list.Text $OwnerPid
    if($null -eq $owned -or $owned.Id -cne $ReservationId -or $owned.State -cne 'Running' -or $owned.ChildPid -ne $ChildPid){throw "QAC ownership changed before QMP '$Command'; no command sent."}
    $processRecord=Get-CimInstance Win32_Process -Filter "ProcessId = $ChildPid" -ErrorAction SilentlyContinue
    if($null -eq $processRecord -or [int]$processRecord.ParentProcessId -ne $OwnerPid -or [string]$processRecord.ExecutablePath -ine [IO.Path]::GetFullPath($script:qemu)){throw "Registered QEMU direct-child identity changed before QMP '$Command'; no command sent."}
    $connections=@(Get-NetTCPConnection -LocalPort $Port -ErrorAction SilentlyContinue)
    $observation=Get-QacS22R10QmpListenerObservation -Connections $connections -Port $Port -ExpectedProcessId $ChildPid
    if(-not $observation.Owned -or -not $observation.AddressMatches -or $observation.ListenerCount -ne 1){throw "Loopback QMP listener is not uniquely owned by the registered child before '$Command'."}
    Invoke-QacS22R10Qmp -Client $Client -Execute $Command -Arguments $Arguments
}

$candidateRoot=if($Candidate -in @('r7-diagnostic-one-pass','irq0-stack-fix-positive-32-pass')){
    Join-Path $phaseRoot ("candidates\"+$Candidate)
}else{
    Join-Path $repoRoot ("out\validation\security3g-r6\candidates\"+$Candidate)
}
$manifestPath=Join-Path $candidateRoot 'candidate-manifest.json'
if(-not(Test-Path -LiteralPath $manifestPath -PathType Leaf)){throw "Candidate manifest missing: $manifestPath"}
$manifest=Get-Content $manifestPath -Raw|ConvertFrom-Json
$r6Evidence=Get-Content (Join-Path $repoRoot 'out\validation\security3g-r6\evidence\r5-observations.json') -Raw|ConvertFrom-Json
$r5SourceEsp=Join-Path $repoRoot 'out\validation\security3g-r5\attempt3\ESP'
$sourceEsp=Join-Path $candidateRoot 'ESP'
foreach($path in @($qacCli,$qemu,$ovmfCode,$ovmfVarsTemplate,$sourceEsp,(Join-Path $candidateRoot 'ovmf-vars.fd'))){if(-not(Test-Path -LiteralPath $path)){throw "Required candidate/QAC input is missing: $path"}}
$expectedPasses=if($Candidate -in @('baseline-one-pass','r7-diagnostic-one-pass')){1}else{32}
if([int]$manifest.pilotPasses -ne $expectedPasses){throw 'Candidate pass count does not match selected R6 candidate.'}

$candidateIdentity=Get-QacS22R10ArtifactIdentity -Path $sourceEsp -Kind directory
$r5Identity=Get-QacS22R10ArtifactIdentity -Path $r5SourceEsp -Kind directory
$sourceByPath=@{}
foreach($file in $r5Identity.Files){$sourceByPath[[string]$file.Path.ToLowerInvariant()]=$file}
$expectedDifferences=[Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
[void]$expectedDifferences.Add('build-identity.txt')
[void]$expectedDifferences.Add('kernel.elf')
[void]$expectedDifferences.Add('Apps/SchedulerPreemptionPilot/bin/amd64/schedulerpreemptionpilot.elf')
$unplannedDifferences=[Collections.Generic.List[string]]::new()
foreach($file in $candidateIdentity.Files){
    $key=[string]$file.Path.ToLowerInvariant()
    if(-not $sourceByPath.ContainsKey($key)){$unplannedDifferences.Add("extra:$($file.Path)");continue}
    $original=$sourceByPath[$key]
    if([string]$file.Sha256 -ine [string]$original.Sha256){
        if(-not $expectedDifferences.Remove([string]$file.Path)){$unplannedDifferences.Add("changed:$($file.Path)")}
    }
    [void]$sourceByPath.Remove($key)
}
foreach($leftover in $sourceByPath.Values){$unplannedDifferences.Add("missing:$($leftover.Path)")}
foreach($expected in $expectedDifferences){$unplannedDifferences.Add("expected-update-not-found:$expected")}
if($unplannedDifferences.Count -gt 0){throw "Candidate ESP differs from R5 outside the three documented R6 replacements: $($unplannedDifferences -join ', ')"}

$buildIdentity=Get-Content (Join-Path $sourceEsp 'build-identity.txt') -Raw
$appManifest=Get-Content (Join-Path $sourceEsp 'Apps\SchedulerPreemptionPilot\app.json') -Raw|ConvertFrom-Json
if($appManifest.id -cne 'com.guidexos.schedulerpreemptionpilot' -or $appManifest.entries[0].executionModel -cne 'timer-preemption-pilot-v1' -or
   $buildIdentity -notmatch 'kernelProfile=development-guest-proof' -or $buildIdentity -notmatch 'GXOS_NATIVE_SCHEDULER_SELFTEST_ACTIVE' -or
   $buildIdentity -notmatch 'GXOS_SECURITY3F_SCHEDULED_NATIVE_ELF_GUEST_PROOF' -or $buildIdentity -notmatch 'GXOS_SECURITY3G_TIMER_PREEMPTION_GUEST_PROOF'){throw 'R6 package/proof metadata is inconsistent.'}
$artifactChecks=[Collections.Generic.List[object]]::new()
function Add-ArtifactCheck { param([string]$Name,[string]$Path,[string]$Expected)
    $actual=(Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash
    $ok=$actual.Equals($Expected,[StringComparison]::OrdinalIgnoreCase)
    $script:artifactChecks.Add([PSCustomObject]@{name=$Name;path=[IO.Path]::GetFullPath($Path);expectedSha256=$Expected;actualSha256=$actual;passed=$ok})
    if(-not $ok){throw "Artifact mismatch: $Name expected=$Expected actual=$actual"}
}
Add-ArtifactCheck 'pilot ELF' (Join-Path $sourceEsp 'Apps\SchedulerPreemptionPilot\bin\amd64\schedulerpreemptionpilot.elf') $manifest.files.pilotElfSha256
Add-ArtifactCheck 'proof kernel' (Join-Path $sourceEsp 'kernel.elf') $manifest.files.kernelSha256
Add-ArtifactCheck 'UEFI bootloader' (Join-Path $sourceEsp 'EFI\BOOT\BOOTX64.EFI') $manifest.files.bootloaderSha256
Add-ArtifactCheck 'runtime ramdisk' (Join-Path $sourceEsp 'ramdisk.img') $manifest.files.ramdiskSha256
Add-ArtifactCheck 'candidate VARS' (Join-Path $candidateRoot 'ovmf-vars.fd') $manifest.files.varsTemplateSha256
Add-ArtifactCheck 'QEMU executable' $qemu $r6Evidence.sourceR5.launch.qemuSha256
Add-ArtifactCheck 'OVMF x64 CODE' $ovmfCode $r6Evidence.sourceR5.launch.codeSha256
Add-ArtifactCheck 'installed VARS template' $ovmfVarsTemplate $manifest.files.varsTemplateSha256
$treeDigestReproduced=$candidateIdentity.Sha256.Equals([string]$manifest.espTreeSha256,[StringComparison]::OrdinalIgnoreCase)

$runId=$Candidate+'-'+[DateTimeOffset]::UtcNow.ToString('yyyyMMddTHHmmssZ')+'-'+[Guid]::NewGuid().ToString('N').Substring(0,8)
$runRoot=Join-Path $phaseRoot ("runs\"+$runId)
$runEsp=Join-Path $runRoot 'ESP'
[void](New-Item -ItemType Directory -Path $runRoot -Force)
Copy-Item -LiteralPath $sourceEsp -Destination $runEsp -Recurse -Force
$runVars=Join-Path $runRoot 'ovmf-vars.fd'
Copy-Item -LiteralPath (Join-Path $candidateRoot 'ovmf-vars.fd') -Destination $runVars -Force
$serialPath=Join-Path $runRoot 'serial.log'
$debugPath=Join-Path $runRoot 'qemu-debug.log'
$qmpTranscript=Join-Path $runRoot 'qmp-transcript.jsonl'
$screenshotPath=Join-Path $runRoot 'desktop-after-pilot.png'
$runEspIdentityBefore=Get-QacS22R10ArtifactIdentity -Path $runEsp -Kind directory
$runVarsBefore=(Get-FileHash $runVars -Algorithm SHA256).Hash
if(-not $runVarsBefore.Equals([string]$manifest.files.varsTemplateSha256,[StringComparison]::OrdinalIgnoreCase)){throw 'Fresh R7 VARS copy failed identity verification.'}
$qmpPort=Get-QacS22R10QmpPortCandidate
$qemuName='SECURITY3G-R7-'+$Candidate
$machine=[string]$manifest.machine
if($machine -cne 'pc,accel=tcg'){throw 'R6 candidate machine property is inconsistent.'}
$qemuArgs=@(
    '-name',$qemuName,'-machine',$machine,'-smp',[string]$manifest.smp,'-m','1024M','-cpu',[string]$manifest.cpu,
    '-drive',"if=pflash,format=raw,unit=0,file=$ovmfCode,readonly=on",
    '-drive',"if=pflash,format=raw,unit=1,file=$runVars",
    '-drive',"format=raw,file=fat:rw:$runEsp",
    '-boot','menu=off','-display','none','-monitor','none','-net','none',
    '-serial',"file:$serialPath",
    '-qmp',"tcp:127.0.0.1:$qmpPort,server=on,wait=off",
    '-no-reboot','-d','guest_errors','-D',$debugPath
)

$preflight=[ordered]@{observedAtUtc=[DateTimeOffset]::UtcNow.ToString('O');commands=[ordered]@{}}
foreach($command in @('status','list','queue')){
    $result=Invoke-QacCli @($command)
    $preflight.commands[$command]=[ordered]@{exitCode=$result.ExitCode;text=$result.Text}
    if($result.ExitCode -ne 0){Write-JsonFile (Join-Path $runRoot 'qac-preflight.json') $preflight;throw "QAC $command preflight failed; no reservation requested."}
}
Write-JsonFile (Join-Path $runRoot 'qac-preflight.json') $preflight
Write-Utf8Text (Join-Path $runRoot 'qac-preflight.txt') (($preflight.commands.status.text)+[Environment]::NewLine+'--- list ---'+[Environment]::NewLine+($preflight.commands.list.text)+[Environment]::NewLine+'--- queue ---'+[Environment]::NewLine+($preflight.commands.queue.text)+[Environment]::NewLine)
$statusText=[string]$preflight.commands.status.text
$listText=[string]$preflight.commands.list.text
$queueText=[string]$preflight.commands.queue.text
$localQemuCount=@(Get-CimInstance Win32_Process|Where-Object{$_.Name -match '^qemu-system.*\.exe$'}).Count
$admissionAvailable=$statusText -match 'Coordinator: Online' -and $statusText -notmatch 'Recovery: Required' -and
    $statusText -match 'QEMU processes: 0 \(0 foreign\)' -and $statusText -match 'Managed sessions: 0; queued: 0; blocked: 0' -and
    $listText -match 'Reservations: 0' -and $listText -match 'Managed sessions: 0' -and $queueText -match 'Queued reservations: 0' -and $localQemuCount -eq 0
if(-not $admissionAvailable){
    Write-JsonFile (Join-Path $runRoot 'run-result.json') ([ordered]@{outcome='SECURITY3G_R7_QAC_DEFERRED';reason='Final QAC preflight was not empty and eligible; no admission request submitted.';localQemuCount=$localQemuCount;preflight=$preflight})
    Write-Host 'SECURITY3G_R7_QAC_DEFERRED'
    exit 20
}

$qemuVersion=(& $qemu --version 2>&1)-join [Environment]::NewLine
$launchRecord=[ordered]@{
    phase='SECURITY3G-R7';candidate=$Candidate;runId=$runId;sourceHead=(git -C $repoRoot rev-parse HEAD).Trim()
    candidateManifestPath=$manifestPath;candidateManifestSha256=(Get-FileHash $manifestPath -Algorithm SHA256).Hash
    candidateEspTreeManifestSha256=[string]$manifest.espTreeSha256;candidateEspTreeQacInventorySha256=$candidateIdentity.Sha256
    candidateEspTreeDigestReproduced=$treeDigestReproduced;candidateEspFileCount=$candidateIdentity.FileCount
    candidateR5Comparison='52 files; only build-identity.txt, kernel.elf, and R6 pilot ELF differ from preserved R5 source ESP'
    artifacts=$artifactChecks.ToArray();qemuPath=$qemu;qemuVersion=$qemuVersion;qemuSha256=(Get-FileHash $qemu -Algorithm SHA256).Hash
    ovmfCodePath=$ovmfCode;ovmfCodeSha256=(Get-FileHash $ovmfCode -Algorithm SHA256).Hash
    installedVarsTemplatePath=$ovmfVarsTemplate;installedVarsTemplateSha256=(Get-FileHash $ovmfVarsTemplate -Algorithm SHA256).Hash
    runEspPath=$runEsp;runEspTreeBeforeSha256=$runEspIdentityBefore.Sha256;runEspFileCount=$runEspIdentityBefore.FileCount
    runVarsPath=$runVars;runVarsSha256BeforeBoot=$runVarsBefore;cpu=[string]$manifest.cpu;machine=$machine;smp=[int]$manifest.smp
    qmpPort=$qmpPort;qemuName=$qemuName;serialPath=$serialPath;debugPath=$debugPath;qemuArguments=$qemuArgs
    qacProject='guideXOSServer';qacMode='acceptance';qacRunUsesQemuAsDirectChild=$true
    qacReservationId=$null;qacCliPid=$null;qemuChildPid=$null;reservationOwnerVerified=$false;directChildVerified=$false;qmpListenerVerified=$false
    workloadBeginObservedAtUtc=$null;workloadEndObservedAtUtc=$null;hostObservedWorkloadElapsedMs=$null
    helloWorldEscapeSent=$false;helloWorldEscapeResult=$null;helloWorldEscapeSentAtUtc=$null
    pilotLaunchObserved=$false;pilotRuntimeId=$null
    qmpInputKeySent=$false;qmpInputKeyResult=$null;inputCallbacksDuringWork=$null
    resultLineObserved=$false;lifecycleCompletionObserved=$false;pilotSchedulerFaulted=$false
    qmpPowerdownRequested=$false;qmpQuitRequested=$false
}
Write-JsonFile (Join-Path $runRoot 'launch.json') $launchRecord
$qacArguments=@('run','--project','guideXOSServer','--mode','acceptance','--',$qemu)+$qemuArgs
$startInfo=[Diagnostics.ProcessStartInfo]::new()
$startInfo.FileName=$qacCli;$startInfo.WorkingDirectory=$repoRoot;$startInfo.UseShellExecute=$false;$startInfo.CreateNoWindow=$true
$startInfo.RedirectStandardOutput=$true;$startInfo.RedirectStandardError=$true
foreach($arg in $qacArguments){$startInfo.ArgumentList.Add([string]$arg)}
$qacProcess=[Diagnostics.Process]::new();$qacProcess.StartInfo=$startInfo
$qmpClient=$null;$reservation=$null;$serialOffset=[int64]0;$serialText='';$beginAt=$null;$endAt=$null
$resultSeen=$false;$lifecycleSeen=$false;$pilotFaulted=$false;$inputSent=$false;$helloWorldEscapeSent=$false;$pilotRuntimeId=$null
$runDeadline=[DateTimeOffset]::UtcNow.AddSeconds($RuntimeTimeoutSeconds)
$nextQacPoll=[DateTimeOffset]::MinValue;$lastProgress=[DateTimeOffset]::UtcNow
if(-not $qacProcess.Start()){throw 'QAC CLI failed to start.'}
$launchRecord.qacCliPid=$qacProcess.Id
$stdoutTask=$qacProcess.StandardOutput.ReadToEndAsync();$stderrTask=$qacProcess.StandardError.ReadToEndAsync()
Write-Host "QAC run started; CLI PID=$($qacProcess.Id), candidate=$Candidate, QMP=127.0.0.1:$qmpPort"
try {
    while([DateTimeOffset]::UtcNow -lt $runDeadline -and -not $qacProcess.HasExited){
        $fresh=Get-SerialFreshText $serialPath ([ref]$serialOffset)
        if($fresh.Length -gt 0){$serialText+=$fresh}
        $now=[DateTimeOffset]::UtcNow
        if(-not $helloWorldEscapeSent -and $serialText.Contains('[NATIVE-ELF] app=Hello World request_window succeeded') -and
           $null -ne $qmpClient -and $null -ne $reservation){
            try{
                [void](Invoke-OwnedQmp $reservation.Id $reservation.ChildPid $qacProcess.Id $qmpPort $qmpClient 'input-send-event' @{events=@(@{type='key';data=@{key=@{type='qcode';data='esc'};down=$true}})})
                Start-Sleep -Milliseconds 100
                [void](Invoke-OwnedQmp $reservation.Id $reservation.ChildPid $qacProcess.Id $qmpPort $qmpClient 'input-send-event' @{events=@(@{type='key';data=@{key=@{type='qcode';data='esc'};down=$false}})})
                $helloWorldEscapeSent=$true;$launchRecord.helloWorldEscapeSent=$true;$launchRecord.helloWorldEscapeSentAtUtc=$now.ToString('O')
                $launchRecord.helloWorldEscapeResult='Sent QMP Escape down/up to close the SECURITY3F HelloWorld sample window and allow main() to reach the SECURITY3G proof launcher.'
                Write-Host 'Closed the proof build HelloWorld window so boot can reach the SECURITY3G launch call.'
            }catch{$launchRecord.helloWorldEscapeError=$_.Exception.Message;$helloWorldEscapeSent=$true}
        }
        $pilotLaunchMatch=[regex]::Match($serialText,'(?m)^\[NATIVE-ELF\] runtime=(?<runtime>[0-9A-Fa-f]{16}) app=SECURITY3G Timer Preemption Pilot launch begin .*$')
        if($pilotLaunchMatch.Success -and -not $launchRecord.pilotLaunchObserved){
            $pilotRuntimeId=$pilotLaunchMatch.Groups['runtime'].Value
            $launchRecord.pilotLaunchObserved=$true;$launchRecord.pilotRuntimeId=$pilotRuntimeId
            Write-Host "SECURITY3G pilot launch observed (runtime $pilotRuntimeId)."
        }
        if($null -eq $beginAt -and $serialText.Contains('[SECURITY3G-R6-WORKLOAD-BEGIN]')){
            $beginAt=$now;$launchRecord.workloadBeginObservedAtUtc=$now.ToString('O')
            Write-Host "Pilot BEGIN observed at $($now.ToString('O'))"
        }
        if($null -eq $endAt -and $serialText.Contains('[SECURITY3G-R6-WORKLOAD-END]')){
            $endAt=$now;$launchRecord.workloadEndObservedAtUtc=$now.ToString('O')
            if($null -ne $beginAt){$launchRecord.hostObservedWorkloadElapsedMs=[Math]::Round(($endAt-$beginAt).TotalMilliseconds,3)}
            Write-Host "Pilot END observed at $($now.ToString('O'))"
        }
        if(-not $resultSeen -and $serialText -match '\[NATIVE-ELF-PREEMPTION\][^\r\n]*appId=com\.guidexos\.schedulerpreemptionpilot[^\r\n]*result=(PASS|FAIL)'){
            $resultSeen=$true;$launchRecord.resultLineObserved=$true;Write-Host 'Pilot preemption result observed.'
        }
        $pilotLifecyclePattern=if($null -ne $pilotRuntimeId){'(?m)^\[NATIVE-ELF\] runtime='+[regex]::Escape($pilotRuntimeId)+' execution=scheduled[^\r\n]*schedulerState=Completed[^\r\n]*stackReleased=yes[^\r\n]*$'}else{$null}
        if(-not $lifecycleSeen -and $null -ne $pilotLifecyclePattern -and $serialText -match $pilotLifecyclePattern){
            $lifecycleSeen=$true;$launchRecord.lifecycleCompletionObserved=$true;Write-Host 'Pilot lifecycle completion and scheduler stack release observed.'
        }
        $pilotFaultPattern=if($null -ne $pilotRuntimeId){'(?m)^\[NATIVE-ELF\] runtime='+[regex]::Escape($pilotRuntimeId)+' execution=scheduled[^\r\n]*schedulerState=Faulted[^\r\n]*stackReleased=yes[^\r\n]*$'}else{$null}
        if(-not $pilotFaulted -and $null -ne $pilotFaultPattern -and $serialText -match $pilotFaultPattern){
            $pilotFaulted=$true;$launchRecord.pilotSchedulerFaulted=$true
            $launchRecord.pilotFaultLifecycleLine=[regex]::Match($serialText,$pilotFaultPattern).Value
            Write-Host 'Pilot reached a terminal scheduler fault; collecting evidence and stopping the owned guest.'
        }
        if($now -ge $nextQacPoll){
            $list=Invoke-QacCli @('list')
            if($list.ExitCode -eq 0){
                $row=Get-OwnedReservationLine $list.Text $qacProcess.Id
                if($null -ne $row){
                    if($row.State -in @('Waiting','Blocked')){
                        $launchRecord.qacReservationId=$row.Id
                        Write-Utf8Text (Join-Path $runRoot 'qac-queue-race.txt') $row.Text
                        $cancel=Invoke-QacCli @('cancel',$row.Id)
                        Write-Utf8Text (Join-Path $runRoot 'qac-queue-race-cancel.txt') $cancel.Text
                        $launchRecord.qacQueueRaceCancelled=$true
                        Write-JsonFile (Join-Path $runRoot 'launch.json') $launchRecord
                        Write-Host 'QAC became occupied after preflight; cancelled this exact queued request without waiting.'
                        break
                    }
                    if($row.State -eq 'Running' -and $row.ChildPid -gt 0){
                        $reservation=$row;$launchRecord.qacReservationId=$row.Id;$launchRecord.reservationOwnerVerified=$true;$launchRecord.qemuChildPid=$row.ChildPid;$launchRecord.qacRunningListText=$list.Text;$inspectRunning=Invoke-QacCli @('inspect',$row.Id);$launchRecord.qacRunningInspectExitCode=$inspectRunning.ExitCode;$launchRecord.qacRunningInspectText=$inspectRunning.Text
                        $record=Get-CimInstance Win32_Process -Filter "ProcessId = $($row.ChildPid)" -ErrorAction SilentlyContinue
                        if($null -ne $record -and [int]$record.ParentProcessId -eq $qacProcess.Id -and [string]$record.ExecutablePath -ieq [IO.Path]::GetFullPath($qemu)){
                            $launchRecord.directChildVerified=$true
                            $connections=@(Get-NetTCPConnection -LocalPort $qmpPort -ErrorAction SilentlyContinue)
                            $observation=Get-QacS22R10QmpListenerObservation -Connections $connections -Port $qmpPort -ExpectedProcessId $row.ChildPid
                            if($observation.Owned -and $observation.AddressMatches -and $observation.ListenerCount -eq 1){
                                $launchRecord.qmpListenerVerified=$true
                                if($null -eq $qmpClient){
                                    $qmpClient=Open-QacS22R10QmpClient -Port $qmpPort -TranscriptPath $qmpTranscript -ConnectTimeoutMilliseconds 5000 -ReadTimeoutMilliseconds 5000
                                    $identity=Initialize-QacS22R10QmpClient -Client $qmpClient -ExpectedName $qemuName
                                    $launchRecord.qmpIdentity=[ordered]@{name=$identity.Name;status=$identity.Status;running=$identity.Running;listener=$observation}
                                    Write-Host "QMP identity verified: $($identity.Name), running=$($identity.Running), child PID=$($row.ChildPid)"
                                }
                            }
                        }
                    }
                }
            }
            $nextQacPoll=$now.AddMilliseconds(750)
        }
        if($Candidate -in @('positive-32-pass','irq0-stack-fix-positive-32-pass') -and $null -ne $beginAt -and $null -eq $endAt -and -not $inputSent -and
           $null -ne $qmpClient -and ($now-$beginAt).TotalMilliseconds -ge 350){
            try{
                [void](Invoke-OwnedQmp $reservation.Id $reservation.ChildPid $qacProcess.Id $qmpPort $qmpClient 'input-send-event' @{events=@(@{type='key';data=@{key=@{type='qcode';data='esc'};down=$true}})})
                Start-Sleep -Milliseconds 200
                [void](Invoke-OwnedQmp $reservation.Id $reservation.ChildPid $qacProcess.Id $qmpPort $qmpClient 'input-send-event' @{events=@(@{type='key';data=@{key=@{type='qcode';data='esc'};down=$false}})})
                $inputSent=$true;$launchRecord.qmpInputKeySent=$true
                $launchRecord.qmpInputKeyResult='QMP input-send-event acknowledged for Escape key down/up during the workload window.'
                Write-Host 'QMP Escape input sent during the observed workload window.'
            }catch{$launchRecord.qmpInputError=$_.Exception.Message;$inputSent=$true}
        }
        if($lifecycleSeen -and $resultSeen -and $null -ne $qmpClient -and -not $launchRecord.qmpPowerdownRequested){
            try{[void](Invoke-OwnedQmp $reservation.Id $reservation.ChildPid $qacProcess.Id $qmpPort $qmpClient 'screendump' @{filename=$screenshotPath;format='png'});$launchRecord.screendumpSucceeded=Test-Path $screenshotPath}
            catch{$launchRecord.screendumpError=$_.Exception.Message}
            try{
                [void](Invoke-OwnedQmp $reservation.Id $reservation.ChildPid $qacProcess.Id $qmpPort $qmpClient 'system_powerdown' @{})
                $launchRecord.qmpPowerdownRequested=$true;Write-Host 'Pilot completed; QMP guest powerdown requested.'
            }catch{$launchRecord.qmpPowerdownError=$_.Exception.Message}
            $powerdownDeadline=[DateTimeOffset]::UtcNow.AddSeconds(10)
            while(-not $qacProcess.HasExited -and [DateTimeOffset]::UtcNow -lt $powerdownDeadline){Start-Sleep -Milliseconds 200}
            if(-not $qacProcess.HasExited){
                [void](Invoke-OwnedQmp $reservation.Id $reservation.ChildPid $qacProcess.Id $qmpPort $qmpClient 'quit' @{})
                $launchRecord.qmpQuitRequested=$true;Write-Host 'Guest did not exit on ACPI powerdown; QMP quit requested for the exact owned child.'
            }
            break
        }
        if($pilotFaulted -and $resultSeen -and $null -ne $qmpClient -and -not $launchRecord.qmpQuitRequested){
            try{[void](Invoke-OwnedQmp $reservation.Id $reservation.ChildPid $qacProcess.Id $qmpPort $qmpClient 'screendump' @{filename=$screenshotPath;format='png'});$launchRecord.screendumpSucceeded=Test-Path $screenshotPath}
            catch{$launchRecord.screendumpError=$_.Exception.Message}
            [void](Invoke-OwnedQmp $reservation.Id $reservation.ChildPid $qacProcess.Id $qmpPort $qmpClient 'quit' @{})
            $launchRecord.qmpQuitRequested=$true;Write-Host 'Terminal pilot fault captured; QMP quit requested for the exact owned child.'
            break
        }
        if(($now-$lastProgress).TotalSeconds -ge 30){Write-Host "Still observing guest; serial bytes=$serialOffset, BEGIN=$($null -ne $beginAt), result=$resultSeen, lifecycle=$lifecycleSeen";$lastProgress=$now}
        Start-Sleep -Milliseconds 100
    }
    if(-not $qacProcess.HasExited -and -not $lifecycleSeen -and -not $pilotFaulted -and $null -ne $qmpClient -and $null -ne $reservation){
        Write-Warning 'Runtime bound reached before lifecycle completion; attempting owned QMP shutdown.'
        try{[void](Invoke-OwnedQmp $reservation.Id $reservation.ChildPid $qacProcess.Id $qmpPort $qmpClient 'system_powerdown' @{});Start-Sleep -Seconds 5}
        catch{$launchRecord.shutdownError=$_.Exception.Message}
        if(-not $qacProcess.HasExited){try{[void](Invoke-OwnedQmp $reservation.Id $reservation.ChildPid $qacProcess.Id $qmpPort $qmpClient 'quit' @{});$launchRecord.qmpQuitRequested=$true}catch{$launchRecord.shutdownError+=(' ; '+$_.Exception.Message)}}
    }
    if(-not $qacProcess.HasExited -and -not $qacProcess.WaitForExit(30000)){throw 'QAC-managed guest has not exited after QMP shutdown; it remains under QAC ownership.'}
} finally { if($null -ne $qmpClient){Close-QacS22R10QmpClient $qmpClient} }

$qacProcess.WaitForExit();$qacExitCode=$qacProcess.ExitCode
$stdout=$stdoutTask.GetAwaiter().GetResult();$stderr=$stderrTask.GetAwaiter().GetResult()
Write-Utf8Text (Join-Path $runRoot 'qac-stdout.txt') $stdout
Write-Utf8Text (Join-Path $runRoot 'qac-stderr.txt') $stderr
$qacExecutionText=$stderr+[Environment]::NewLine+$stdout
$launchRecord.qacExecutionText=$qacExecutionText
if($null -eq $reservation){
    $requestMatch=[regex]::Match($qacExecutionText,'QAC reservation requested: id=(?<id>[a-f0-9]{32})')
    $childMatch=[regex]::Match($qacExecutionText,'QAC QEMU launched: reservation=(?<id>[a-f0-9]{32}) pid=(?<pid>[0-9]+)')
    if($requestMatch.Success){$launchRecord.qacReservationId=$requestMatch.Groups['id'].Value}
    if($childMatch.Success){
        $launchRecord.qacReservationId=$childMatch.Groups['id'].Value
        $launchRecord.qemuChildPid=[int]$childMatch.Groups['pid'].Value
        $launchRecord.qacManagedChildLaunched=$true
    }
    if($launchRecord.qacReservationId){$reservation=[PSCustomObject]@{Id=$launchRecord.qacReservationId;ChildPid=$launchRecord.qemuChildPid}}
}
$serialText+=Get-SerialFreshText $serialPath ([ref]$serialOffset)
$runEspIdentityAfter=Get-QacS22R10ArtifactIdentity -Path $runEsp -Kind directory
$runVarsAfter=if(Test-Path $runVars){(Get-FileHash $runVars -Algorithm SHA256).Hash}else{$null}
$launchRecord.qacCliExitCode=$qacExitCode;$launchRecord.qemuExitCode=$qacExitCode
$launchRecord.serialBytes=if(Test-Path $serialPath){(Get-Item $serialPath).Length}else{0}
$launchRecord.serialSha256=if(Test-Path $serialPath){(Get-FileHash $serialPath -Algorithm SHA256).Hash}else{$null}
$launchRecord.debugSha256=if(Test-Path $debugPath){(Get-FileHash $debugPath -Algorithm SHA256).Hash}else{$null}
$launchRecord.runEspTreeAfterSha256=$runEspIdentityAfter.Sha256;$launchRecord.runEspTreeUnchanged=$runEspIdentityBefore.Sha256 -eq $runEspIdentityAfter.Sha256
$launchRecord.runVarsSha256AfterBoot=$runVarsAfter;$launchRecord.runVarsChanged=$null -ne $runVarsAfter -and $runVarsBefore -ne $runVarsAfter
$launchRecord.workloadPassesLine=[regex]::Match($serialText,'(?m)^.*SECURITY3G-R6-WORKLOAD passes=.*$').Value
$launchRecord.beginDiagnosticLine=[regex]::Match($serialText,'(?m)^\[NATIVE-ELF-PREEMPTION-DIAG\] begin .*$').Value
$launchRecord.endDiagnosticLine=[regex]::Match($serialText,'(?m)^\[NATIVE-ELF-PREEMPTION-DIAG\] end .*$').Value
$launchRecord.preemptionResultLine=[regex]::Match($serialText,'(?m)^\[NATIVE-ELF-PREEMPTION\].*$').Value
$launchRecord.pilotLaunchLine=[regex]::Match($serialText,'(?m)^\[NATIVE-ELF\] runtime=[0-9A-Fa-f]{16} app=SECURITY3G Timer Preemption Pilot launch begin .*$').Value
$launchRecord.lifecycleLine=if($null -ne $pilotRuntimeId){[regex]::Match($serialText,'(?m)^\[NATIVE-ELF\] runtime='+[regex]::Escape($pilotRuntimeId)+' execution=scheduled[^\r\n]*schedulerState=Completed[^\r\n]*stackReleased=yes[^\r\n]*$').Value}else{''}
$launchRecord.schedulerInitLines=@([regex]::Matches($serialText,'(?m)^\[NATIVE-SCHEDULER\].*$')|ForEach-Object{$_.Value})
$launchRecord.pitInitLines=@([regex]::Matches($serialText,'(?m)^\[PIT\].*$')|ForEach-Object{$_.Value})
$launchRecord.irqInitLines=@([regex]::Matches($serialText,'(?m)^\[IRQ\].*$')|ForEach-Object{$_.Value})
if($launchRecord.preemptionResultLine -match 'desktopInputCallbacksDuringWork=0x([0-9A-Fa-f]+)'){$launchRecord.inputCallbacksDuringWork=[Convert]::ToUInt64($Matches[1],16)}
$launchRecord.candidateTreeDigestLimitation=if($treeDigestReproduced){$null}else{'R6 ESP tree digest not reproducible with current QAC inventory helper; all 52 files match R5 except the three expected R6 replacements, and all manifest-listed artifact hashes match.'}
if($reservation){
    $inspect=Invoke-QacCli @('inspect',$reservation.Id)
    $launchRecord.qacFinalInspectExitCode=$inspect.ExitCode
    $launchRecord.qacFinalInspectText=$inspect.Text
    if($inspect.ExitCode -eq 0){
        $inspectObject=$inspect.Text|ConvertFrom-Json
        $launchRecord.qacFinalReservationReleased=[string]$inspectObject.state -ceq 'Released'
        $launchRecord.qacManagedChildIdentity=$inspectObject
    }
}
$finalStatus=Invoke-QacCli @('status');$finalList=Invoke-QacCli @('list');$finalQueue=Invoke-QacCli @('queue')
$launchRecord.qacFinalStatus=$finalStatus.Text;$launchRecord.qacFinalList=$finalList.Text;$launchRecord.qacFinalQueue=$finalQueue.Text
$launchRecord.runResult=if($pilotFaulted -and $resultSeen -and $launchRecord.qacFinalReservationReleased -and $launchRecord.runEspTreeUnchanged){'pilot-scheduler-fault-cleanup-verified'}elseif($resultSeen -and $lifecycleSeen -and $launchRecord.qacFinalReservationReleased -and $launchRecord.runEspTreeUnchanged){'guest-completed-cleanup-verified'}else{'guest-incomplete-or-partial'}
Write-JsonFile (Join-Path $runRoot 'launch.json') $launchRecord
$runResult=[ordered]@{
    outcome=$launchRecord.runResult;candidate=$Candidate;runId=$runId;runRoot=$runRoot
    qacReservationId=$launchRecord.qacReservationId;qacCliPid=$launchRecord.qacCliPid;qemuChildPid=$launchRecord.qemuChildPid
    qacExitCode=$qacExitCode;reservationReleased=$launchRecord.qacFinalReservationReleased
    pilotLaunchObserved=$launchRecord.pilotLaunchObserved;pilotRuntimeId=$launchRecord.pilotRuntimeId
    helloWorldEscapeSent=$launchRecord.helloWorldEscapeSent;pilotSchedulerFaulted=$pilotFaulted
    resultLineObserved=$resultSeen;lifecycleCompletionObserved=$lifecycleSeen
    workloadBeginObservedAtUtc=$launchRecord.workloadBeginObservedAtUtc;workloadEndObservedAtUtc=$launchRecord.workloadEndObservedAtUtc
    hostObservedWorkloadElapsedMs=$launchRecord.hostObservedWorkloadElapsedMs
    beginDiagnosticLine=$launchRecord.beginDiagnosticLine;endDiagnosticLine=$launchRecord.endDiagnosticLine
    preemptionResultLine=$launchRecord.preemptionResultLine;lifecycleLine=$launchRecord.lifecycleLine;workloadPassesLine=$launchRecord.workloadPassesLine
    runVarsSha256BeforeBoot=$runVarsBefore;runVarsSha256AfterBoot=$runVarsAfter;runEspTreeUnchanged=$launchRecord.runEspTreeUnchanged
    screenshot=$launchRecord.screendumpSucceeded;qacFinalStatus=$finalStatus.Text;qacFinalList=$finalList.Text;qacFinalQueue=$finalQueue.Text
}
Write-JsonFile (Join-Path $runRoot 'run-result.json') $runResult
Write-Host "Run record: $runRoot"
Write-Host "QAC exit=$qacExitCode, reservationReleased=$($launchRecord.qacFinalReservationReleased), lifecycle=$lifecycleSeen"
if(Test-Path $screenshotPath){Write-Host "Desktop screenshot: $screenshotPath"}
if(-not $resultSeen -or (-not $lifecycleSeen -and -not $pilotFaulted) -or -not $launchRecord.qacFinalReservationReleased -or -not $launchRecord.runEspTreeUnchanged){exit 30}
exit $qacExitCode
