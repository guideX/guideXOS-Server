[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$OutputDirectory,
    [string]$SecurityEvtx
)

# Read-only collection for the quarantined reservation. Run under an account
# authorized to read Security, or supply an authorized Security EVTX export.
$ErrorActionPreference = 'Stop'
$outputPath = [IO.Path]::GetFullPath($OutputDirectory)
if (Test-Path -LiteralPath $outputPath) { throw 'Output directory must not already exist.' }
New-Item -ItemType Directory -Path $outputPath | Out-Null
$utf8 = [Text.UTF8Encoding]::new($false)
$start = '2026-12-19T20:49:30.000Z'
$end = [DateTime]::UtcNow.ToString('yyyy-MM-ddTHH:mm:ss.fffZ')
$source = if ($SecurityEvtx) { (Resolve-Path -LiteralPath $SecurityEvtx).Path } else { 'Security' }
$sourceHash = if ($SecurityEvtx) { (Get-FileHash -LiteralPath $source -Algorithm SHA256).Hash } else { $null }
$records = @{}
$queries = @()
$failure = $null

function Find-QacAuditEvents([string]$predicate) {
    $xpath = "*[System[(EventID=4688 or EventID=4689) and TimeCreated[@SystemTime >= '$start' and @SystemTime <= '$end']] and EventData[$predicate]]"
    $script:queries += $xpath
    $arguments = @{ FilterXPath = $xpath; ErrorAction = 'Stop' }
    if ($SecurityEvtx) { $arguments.Path = $source } else { $arguments.LogName = 'Security' }
    try { Get-WinEvent @arguments }
    catch { if ($_.FullyQualifiedErrorId -notlike 'NoMatchingEventsFound*') { throw } }
}

function Get-QacPidPredicate([int]$processId, [string[]]$fields) {
    $hex = '0x{0:x}' -f $processId
    $upperHex = '0x{0:X}' -f $processId
    $terms = foreach ($field in $fields) {
        foreach ($value in @($hex, $upperHex, $processId.ToString())) {
            "Data[@Name='$field']='$value'"
        }
    }
    '(' + ($terms -join ' or ') + ')'
}

function Read-QacAuditFields($eventRecord) {
    $xml = [xml]$eventRecord.ToXml()
    $fields = @{}
    foreach ($node in $xml.Event.EventData.Data) { $fields[[string]$node.Name] = [string]$node.'#text' }
    return $fields
}

function Convert-QacAuditPid([string]$value) {
    if ($value -match '^0x[0-9a-f]+$') { return [Convert]::ToInt32($value.Substring(2), 16) }
    $number = 0
    if ([int]::TryParse($value, [ref]$number)) { return $number }
    return 0
}

try {
    $ownerPredicate = Get-QacPidPredicate 11064 @('NewProcessId', 'ProcessId')
    $initial = @(Find-QacAuditEvents $ownerPredicate)
    $childIds = @()
    foreach ($record in $initial) {
        $records[[string]$record.RecordId] = $record
        $fields = Read-QacAuditFields $record
        if ($record.Id -eq 4688 -and (Convert-QacAuditPid $fields['ProcessId']) -eq 11064) {
            $candidate = Convert-QacAuditPid $fields['NewProcessId']
            if ($candidate -gt 0) { $childIds += $candidate }
        }
    }
    foreach ($childId in ($childIds | Sort-Object -Unique)) {
        # Include creation records to expose PID reuse as well as termination.
        $predicate = Get-QacPidPredicate $childId @('NewProcessId', 'ProcessId')
        foreach ($record in @(Find-QacAuditEvents $predicate)) { $records[[string]$record.RecordId] = $record }
    }
} catch { $failure = $_.Exception.Message }

$summary = @()
foreach ($record in ($records.Values | Sort-Object TimeCreated, RecordId)) {
    $fields = Read-QacAuditFields $record
    $summary += [ordered]@{
        recordId = $record.RecordId
        eventId = $record.Id
        timeUtc = $record.TimeCreated.ToUniversalTime().ToString('o')
        computer = $record.MachineName
        fields = $fields
    }
    [IO.File]::WriteAllText((Join-Path $outputPath ("event-{0}.xml" -f $record.RecordId)), $record.ToXml(), $utf8)
}
$manifest = [ordered]@{
    reservationId = 'a8fb667bd6e2476f83511e107fa0e64f'
    ownerPid = 11064
    expectedOwnerStartUtc = '2026-12-19T20:50:33.3729531Z'
    source = $source
    sourceSha256 = $sourceHash
    collectorHost = $env:COMPUTERNAME
    collectedBy = [Security.Principal.WindowsIdentity]::GetCurrent().Name
    startUtc = $start
    endUtc = $end
    queries = $queries
    error = $failure
    records = $summary
    assessment = 'Unassessed. Review process lifetimes, host, PID reuse and independent client launch records.'
}
[IO.File]::WriteAllText((Join-Path $outputPath 'collection.json'), ($manifest | ConvertTo-Json -Depth 12), $utf8)
$hashes = @(Get-ChildItem -LiteralPath $outputPath -File | ForEach-Object {
    [ordered]@{ path = $_.Name; bytes = $_.Length; sha256 = (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash }
})
[IO.File]::WriteAllText((Join-Path $outputPath 'SHA256-INVENTORY.json'), (ConvertTo-Json -InputObject $hashes -Depth 4), $utf8)
if ($failure) { Write-Error "Collection incomplete: $failure" -ErrorAction Continue; exit 2 }
Write-Output "Collected $($records.Count) candidate records. Review is required."
