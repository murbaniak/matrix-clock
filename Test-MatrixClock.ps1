#requires -Version 5.1
<#
.SYNOPSIS
Matrix Clock acceptance for Wokwi Basic with the development REST listener.
.DESCRIPTION
Use disposable settings. All runs A through F, including a manual factory reset.
Run G through J separately. I and J require confirmation before a REST factory reset.
Stop on the first failure. Reconcile uncertain
mutations through GET or authentication before rerunning. Use the checked-in localhost forward.
.EXAMPLE
.\Test-MatrixClock.ps1 -Group B
.EXAMPLE
$new = [pscredential]::new('admin', (Read-Host 'Disposable password' -AsSecureString))
.\Test-MatrixClock.ps1 -Group All -NewCredential $new
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)][ValidateSet('A','B','C','D','E','F','G','H','I','J','All')][string]$Group,
    [uri]$Api = 'http://localhost:8180/api/v1',
    [pscredential]$Credential,
    [pscredential]$NewCredential,
    [ValidateRange(1,300)][int]$TimeoutSeconds = 30,
    [ValidateRange(6,300)][int]$SaveTimeoutSeconds = 30,
    [string]$SerialLogPath,
    [switch]$AllowNonLoopback
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$utf8 = [Text.UTF8Encoding]::new($false,$true)
$merge = 'application/merge-patch+json'
$celsius = '{"display":{"temperatureUnit":"celsius"}}'
$fahrenheit = '{"display":{"temperatureUnit":"fahrenheit"}}'
$manual80 = '{"display":{"brightness":{"manualPercent":80}}}'
$original = '{"display":{"brightness":{"mode":"automatic","manualPercent":100},"views":{"scrolling":{"text":"MATRIX CLOCK","appearance":{"foregroundColor":"lime"}}}},"services":{"dateTime":{"ntpServers":["ch.pool.ntp.org","pool.ntp.org","time.google.com"]}}}'
$rows = [Collections.Generic.List[object]]::new()
$case = 'Preflight'
$script:password = 'admin'
$script:stale = $null

function Check([bool]$Ok,[string]$Message) {
    if (!$Ok) { throw $Message }
}
function Mark([string]$Detail,[string]$Result='PASS') {
    $rows.Add([pscustomobject]@{Case=$script:case; Result=$Result; Detail=$Detail})
    Write-Host "$Result $script:case  $Detail"
}
function Physical([string]$Instruction) {
    Write-Host $Instruction
    Check ((Read-Host 'Type YES after completing and verifying the action or press Enter to stop') -ceq 'YES') 'Physical action not confirmed'
}
function Quote-Curl([string]$Value) {
    '"' + $Value.Replace('\','\\').Replace('"','\"') + '"'
}
function Call {
    param(
        [string]$Route,[int]$Status,[string]$Method='GET',
        [string]$Body,[string]$Tag,[string]$Type,
        [string]$Code,[string]$Auth=$script:password,
        [switch]$NoAuth,[switch]$SecretBody,[switch]$EmptyLength,
        [switch]$BootProbe,[int]$RequestTimeoutSeconds=$TimeoutSeconds
    )
    # No credentials in command arguments, environment, files or displayed output.
    $options = @('silent','show-error','ipv4','http1.1','include','noproxy = "*"',
        "max-time = $RequestTimeoutSeconds",
        "request = $(Quote-Curl $Method)",
        "url = $(Quote-Curl ($apiBase + '/' + $Route))")
    if (!$NoAuth) { $options += 'basic', "user = $(Quote-Curl ('admin:' + $Auth))" }
    if ($Tag) { $options += "header = $(Quote-Curl ('If-Match: ' + $Tag))" }
    if ($Type) { $options += "header = $(Quote-Curl ('Content-Type: ' + $Type))" }
    if ($EmptyLength) { $options += 'header = "Content-Length: 0"' }
    if ($PSBoundParameters.ContainsKey('Body')) {
        $options += 'header = "Expect:"'
        if ($SecretBody) {
            $options += "data-binary = $(Quote-Curl $Body)"
        } else {
            [IO.File]::WriteAllText($tempBody,$Body,$utf8)
            $options += "data-binary = $(Quote-Curl ('@' + $tempBody))"
        }
    }
    $process = [Diagnostics.Process]::new()
    $buffer = [IO.MemoryStream]::new()
    $process.StartInfo.FileName = $curl
    $process.StartInfo.Arguments = '-q --config -'
    $process.StartInfo.UseShellExecute = $false
    $process.StartInfo.CreateNoWindow = $true
    $process.StartInfo.RedirectStandardInput = $true
    $process.StartInfo.RedirectStandardOutput = $true
    $process.StartInfo.RedirectStandardError = $true
    $process.StartInfo.EnvironmentVariables.Remove('SSLKEYLOGFILE')
    $timer = [Diagnostics.Stopwatch]::StartNew()
    if ($Group -eq 'J') { Write-Host ("  {0:o} {1} /{2}" -f [DateTime]::UtcNow,$Method,$Route) }
    try {
        [void]$process.Start()
        $stdout = $process.StandardOutput.BaseStream.CopyToAsync($buffer)
        $stderr = $process.StandardError.ReadToEndAsync()
        $inputBytes = $utf8.GetBytes(($options -join [Environment]::NewLine) + [Environment]::NewLine)
        try {
            $process.StandardInput.BaseStream.Write($inputBytes,0,$inputBytes.Length)
        } finally {
            [Array]::Clear($inputBytes,0,$inputBytes.Length)
            $options = $null
            $process.StandardInput.Close()
        }
        $process.WaitForExit()
        [void]$stdout.GetAwaiter().GetResult()
        [void]$stderr.GetAwaiter().GetResult()
        $exitCode = $process.ExitCode
        $bytes = $buffer.ToArray()
    } finally {
        $timer.Stop()
        $process.Dispose()
        $buffer.Dispose()
        [IO.File]::Delete($tempBody)
    }
    # ASCII decoding preserves byte offsets. Decode the JSON separately as UTF-8.
    $wire = [Text.Encoding]::ASCII.GetString($bytes)
    $crlf = [string][char]13 + [char]10
    $offset = 0
    $actual = 0
    $headers = @{}
    do {
        $end = $wire.IndexOf($crlf + $crlf,$offset,[StringComparison]::Ordinal)
        if ($wire.Substring($offset) -match '^HTTP/\d\.\d (\d{3})\b') { $actual = [int]$Matches[1] }
        if ($end -lt 0) { break }
        $headers = @{}
        foreach ($line in ($wire.Substring($offset,$end-$offset) -split '\r\n')) {
            if ($line -match '^([^:]+):[ \t]*(.*)$') { $headers[$Matches[1]] = $Matches[2].Trim() }
        }
        $offset = $end + 4
    } while ($actual -ge 100 -and $actual -lt 200 -and $offset -lt $bytes.Length)
    $size = if ($end -lt 0) { 0 } else { $bytes.Length-$offset }
    $ms = $timer.Elapsed.TotalMilliseconds
    if ($BootProbe -and $bytes.Length -eq 0 -and $exitCode -in @(7,52,56)) {
        Write-Host "  Reboot listener unavailable (curl $exitCode)"
        return
    }
    Write-Host ('  {0} /{1} HTTP {2} curl {3} {4:N0} ms {5} body bytes' -f $Method,$Route,$actual,$exitCode,$ms,$size)
    Check ($exitCode -eq 0) "curl transport failure ($exitCode). A mutation may have taken effect."
    $stopping = $BootProbe -and $actual -eq 503
    Check ($end -ge 0 -and ($actual -eq $Status -or $stopping)) "Expected HTTP $Status and complete response headers"
    if ($headers.ContainsKey('Content-Length')) {
        Check ($headers['Content-Length'] -match '^\d+$' -and [long]$headers['Content-Length'] -eq $size) 'Incomplete response body'
    } elseif ($Code -or $stopping) { throw 'Missing error response Content-Length' }
    $raw = $utf8.GetString($bytes,$offset,$size)
    $json = $null
    if ($actual -eq 204) {
        Check ($size -eq 0) 'Expected an empty HTTP 204'
    } else {
        Check ($headers['Content-Type'] -match '^application/json(?:;|$)') 'Expected application/json'
        try { $json = ConvertFrom-Json -InputObject $raw }
        catch { throw 'Invalid or incomplete JSON response' }
        if ($stopping) {
            Check ($json.error.code -ceq 'unavailable' -and $json.error.message -ceq 'Server is stopping') 'Unexpected HTTP 503 during reboot'
            return
        }
        if ($Code) {
            Check ($json.error.code -ceq $Code -and ![string]::IsNullOrWhiteSpace($json.error.message)) "Expected structured REST error $Code"
        }
    }
    [pscustomobject]@{Headers=$headers; Raw=$raw; Json=$json; Ms=$ms}
}
function Snapshot($Response) {
    $tag = $Response.Headers['ETag']
    Check ($tag -cmatch '^"([0-9a-f]{32})-(\d+)"$') 'Invalid strong ETag'
    $boot = $Matches[1]
    $rev = [long]$Matches[2]
    $save = $Response.Headers['X-Config-Persistence']
    $restart = $Response.Headers['X-Config-Restart-Required']
    Check ($Response.Json.schemaVersion -eq 16) 'Expected configuration schema 16'
    Check ($save -cin @('saved','pending','failed') -and $restart -cin @('true','false')) 'Invalid configuration status headers'
    Write-Host "  ETag $tag, persistence $save, restart required $restart"
    [pscustomobject]@{Tag=$tag; Boot=$boot; Rev=$rev; Save=$save; Restart=$restart; Raw=$Response.Raw; Json=$Response.Json; Ms=$Response.Ms}
}
function Config { Snapshot (Call config 200) }
function Same($Before,$After) {
    Check ($Before.Tag -ceq $After.Tag -and $Before.Raw -ceq $After.Raw) 'Full configuration or ETag changed unexpectedly'
}
function Patch([string]$Json,$Before,[int]$Delta=1) {
    $after = Snapshot (Call config 200 -Method PATCH -Tag $Before.Tag -Type $merge -Body $Json)
    Check ($after.Boot -ceq $Before.Boot -and $after.Rev -eq ($Before.Rev+$Delta)) "Expected revision delta $Delta within the same boot"
    if (!$Delta) { Same $Before $after }
    $after
}
function Saved($Expected) {
    $timer = [Diagnostics.Stopwatch]::StartNew()
    $actual = $Expected
    while ($actual.Save -cne 'saved') {
        Check ($actual.Save -cne 'failed') 'Device reported a configuration save failure'
        Check ($timer.Elapsed.TotalSeconds -lt $SaveTimeoutSeconds) 'Timed out waiting for deferred save'
        Start-Sleep -Milliseconds 500
        $actual = Config
        Same $Expected $actual
    }
    $actual
}
function Wait-PhysicalConfig($Before,[scriptblock]$IsExpected,[string]$Description) {
    $timer = [Diagnostics.Stopwatch]::StartNew()
    while ($timer.Elapsed.TotalSeconds -lt $SaveTimeoutSeconds) {
        $actual = Config
        Check ($actual.Boot -ceq $Before.Boot) 'Boot changed while waiting for a physical configuration edit'
        Check ($actual.Rev -ge $Before.Rev) 'Configuration revision went backwards'
        Check ($actual.Save -cne 'failed') 'Device reported a configuration save failure'
        if ($actual.Rev -eq $Before.Rev) {
            Same $Before $actual
        } else {
            Check ($actual.Tag -cne $Before.Tag) 'Advanced configuration revision reused the previous ETag'
            if ((& $IsExpected $actual) -and $timer.Elapsed.TotalSeconds -lt $SaveTimeoutSeconds) {
                return $actual
            }
        }
        Start-Sleep -Milliseconds 500
    }
    Check $false "Timed out waiting for $Description and an advanced revision"
}
function Rebooted($Before,[string]$Instruction) {
    Physical $Instruction
    $after = Config
    Check ($after.Boot -cne $Before.Boot -and $after.Raw -ceq $Before.Raw -and $after.Save -ceq 'saved' -and $after.Restart -ceq 'false') 'Expected a new boot with the exact saved configuration and no pending restart'
    $after
}
function Resources([switch]$AllowZero) {
    $d = (Call diagnostics 200).Json
    foreach ($key in 'freeHeapBytes','minimumFreeHeapBytes','largestFreeBlockBytes') {
        Check ($d.$key -is [ValueType] -and ($d.$key -gt 0 -or ($AllowZero -and $d.$key -eq 0))) "Missing or invalid $key"
    }
    $stacks = $d.taskStackHeadroomBytes
    Check ($stacks.http -is [ValueType] -and ($stacks.http -gt 0 -or ($AllowZero -and $stacks.http -eq 0))) 'Missing or exhausted HTTP stack headroom'
    Write-Host "  Heap bytes free=$($d.freeHeapBytes) minimum=$($d.minimumFreeHeapBytes) largest=$($d.largestFreeBlockBytes)"
    Write-Host "  Stack headroom bytes HTTP=$($stacks.http) display=$($stacks.display) weather=$($stacks.weather), LittleFS used=$($d.littleFs.usedBytes)"
}
function Timings([string]$Label) {
    Resources
    $before = Config
    $samples = @(1..5 | ForEach-Object {
        $sample = Config
        Same $before $sample
        $sample.Ms
    })
    $stats = $samples | Measure-Object -Minimum -Maximum -Average
    Write-Host ('  {0} GET /config n=5, min/mean/max {1:N0}/{2:N0}/{3:N0} ms' -f $Label,$stats.Minimum,$stats.Average,$stats.Maximum)
    Resources
}
function Reject([int]$Status,[string]$Code,$Before,[string]$Body,[string]$Tag=$Before.Tag,[string]$Type=$merge,[switch]$NoAuth,[switch]$EmptyLength) {
    $request = @{Route='config';Status=$Status;Code=$Code;Method='PATCH';Tag=$Tag;Type=$Type;NoAuth=$NoAuth;EmptyLength=$EmptyLength}
    if (!$EmptyLength) { $request.Body = $Body }
    [void](Call @request)
    if ($Status -eq 401) { Start-Sleep -Milliseconds 1250 }
    Same $Before (Config)
    Mark "HTTP $Status, complete $Code body, clean curl exit, unchanged configuration"
}
function Run-A {
    $script:case = 'A-baseline'
    [void](Call system 200)
    Resources
    Mark 'Captured system and resource baseline'
    $script:case = 'A1-A8'
    $before = Saved (Config)
    Check ($before.Restart -ceq 'false') 'Start A with no pending restart'
    if ($before.Json.display.temperatureUnit -ceq 'fahrenheit') { $before = Saved (Patch $celsius $before) }
    $script:stale = $before.Tag
    $after = Patch $fahrenheit $before
    Check ($after.Json.display.temperatureUnit -ceq 'fahrenheit' -and $after.Save -ceq 'pending' -and $after.Restart -ceq 'false') 'Expected Fahrenheit, pending persistence and live application'
    $after = Saved $after
    Mark 'HTTP 200, schema 16, Fahrenheit, one revision, pending then saved with same ETag'
    $script:case = 'A9-A10'
    $repeat = Patch $fahrenheit $after 0
    $empty = Patch '{}' $after 0
    Check ($repeat.Save -ceq 'saved' -and $empty.Save -ceq 'saved' -and
        $repeat.Restart -ceq 'false' -and $empty.Restart -ceq 'false') 'No-op changed save or restart status'
    Same $after (Config)
    Resources
    Mark 'Repeat Fahrenheit and empty no-ops preserve revision and configuration'
    $script:case = 'A-display'
    Physical 'Select a temperature view and verify it displays Fahrenheit.'
    Mark 'Fahrenheit visible on display'
}
function Run-B {
    $script:case = 'B1'
    $base = Saved (Config)
    $tag = $script:stale
    if (!$tag) {
        $different = if ($base.Rev -gt 0) { $base.Rev-1 } else { 1 }
        $tag = '"{0}-{1}"' -f $base.Boot,$different
    }
    Mark 'Captured full baseline and a same-boot nonmatching revision'
    $script:case = 'B2'; Reject 412 revision_mismatch $base $celsius -Tag $tag
    $script:case = 'B3'; Reject 428 precondition_required $base $celsius -Tag ''
    $script:case = 'B4'; Reject 400 invalid_request $base '{"display":'
    $script:case = 'B5'; Reject 422 validation_failed $base '{"display":{"temperatureUnit":"kelvin"}}'
    $script:case = 'B6'; Reject 422 validation_failed $base '{"display":{"unknownProperty":123}}'
    $script:case = 'B7'; Reject 422 validation_failed $base '{"display":{"temperatureUnit":null}}'
    $script:case = 'B8'; Reject 422 validation_failed $base '{"schemaVersion":17}'
    $script:case = 'B9'; Reject 422 validation_failed $base '{"display":{"temperatureUnit":"celsius","brightness":{"manualPercent":150}}}'
    if ($base.Json.display.temperatureUnit -ceq 'celsius') {
        $script:case = 'B9-effective'
        Reject 422 validation_failed $base '{"display":{"temperatureUnit":"fahrenheit","brightness":{"manualPercent":150}}}'
    }
    $script:case = 'B10'; Reject 415 unsupported_media_type $base $celsius -Type application/json
    $script:case = 'B11'
    Reject 413 payload_too_large $base ('{"display":{"views":{"scrolling":{"text":"' + ('A' * 5000) + '"}}}}')
    $script:case = 'B12'; Reject 401 unauthorized $base $celsius -NoAuth
    $script:case = 'B15'; Reject 415 unsupported_media_type $base -Type application/json -EmptyLength
    $script:case = 'B-415-retest'; Reject 415 unsupported_media_type $base $fahrenheit -Type application/json -Tag ''
    $script:case = 'B-413-retest'; Reject 413 payload_too_large $base ((' ' * 5044) + '{}')
    $script:case = 'B13-B14'
    Same $base (Config)
    Resources
    Mark 'Final configuration integrity and diagnostics'
}
function Run-C {
    $script:case = 'C-no-op'
    $base = Saved (Config)
    Check ($base.Restart -ceq 'false') 'Start C with no pending restart'
    # Confirm the fixture before sending the exact no-op.
    $display = $base.Json.display
    $expectedNtp = @('ch.pool.ntp.org','pool.ntp.org','time.google.com')
    Check ($display.brightness.mode -ceq 'automatic' -and $display.brightness.manualPercent -eq 100 -and
        $display.views.scrolling.text -ceq 'MATRIX CLOCK' -and $display.views.scrolling.appearance.foregroundColor -ceq 'lime' -and
        ($base.Json.services.dateTime.ntpServers -join '|') -ceq ($expectedNtp -join '|')) 'C requires the original Wokwi brightness, scrolling and NTP values'
    $base = Patch $original $base 0
    Mark 'Exact multi-branch no-op preserved revision and complete JSON'
    if ($base.Json.display.temperatureUnit -cne 'celsius') {
        $script:case = 'C-baseline-patch'
        $base = Patch $celsius $base
        $script:case = 'C-baseline-save'
        $base = Saved $base
    }
    $script:case = 'C-Fahrenheit-patch'
    $before = Patch $fahrenheit $base
    $script:case = 'C-Fahrenheit-save'
    $before = Saved $before
    $script:case = 'C1'
    $manual = Patch '{"display":{"brightness":{"mode":"manual","manualPercent":40}}}' $before
    $brightness = $manual.Json.display.brightness
    Check ($brightness.mode -ceq 'manual' -and $brightness.manualPercent -eq 40 -and
        $brightness.automaticCorrectionPercent -eq $display.brightness.automaticCorrectionPercent -and $manual.Restart -ceq 'false') 'Unexpected brightness or restart metadata'
    Physical 'Verify the display dims at 40% manual brightness.'
    Mark 'Atomic manual brightness applied live, preserving automatic correction'
    $script:case = 'C2'
    Physical 'Outside the settings menu, press PLUS twice to raise brightness to 50%.'
    $physical = Wait-PhysicalConfig $manual {
        param($Snapshot)
        $Snapshot.Json.display.brightness.manualPercent -eq 50
    } '50% manual brightness'
    $expected = $manual.Raw | ConvertFrom-Json
    $expected.display.brightness.manualPercent = 50
    Check ((ConvertTo-Json $expected -Depth 20 -Compress) -ceq
        (ConvertTo-Json $physical.Json -Depth 20 -Compress) -and
        $physical.Restart -ceq $manual.Restart) 'Physical brightness edit changed unrelated configuration or restart status'
    $script:case = 'C2-save'
    $physical = Saved $physical
    Mark 'Physical brightness edits reflected in REST and saved'
    $script:case = 'C3'
    Reject 412 revision_mismatch $physical $manual80 -Tag $before.Tag
    $scalar = Patch $manual80 $physical
    Check ($scalar.Json.display.brightness.mode -ceq 'manual' -and $scalar.Json.display.brightness.manualPercent -eq 80 -and
        $scalar.Json.display.brightness.automaticCorrectionPercent -eq $brightness.automaticCorrectionPercent) 'Current-tag scalar update failed to preserve brightness siblings'
    Mark 'Current-tag 80% PATCH merged successfully'
    $script:case = 'C4'
    $expected = $scalar.Json.display.views.scrolling
    $expected.text = 'REST API TEST'
    $expected.appearance.foregroundColor = 'red'
    $scroll = Patch '{"display":{"views":{"scrolling":{"text":"REST API TEST","appearance":{"foregroundColor":"red"}}}}}' $scalar
    Check ($scroll.Restart -ceq 'true' -and
        (ConvertTo-Json $expected -Depth 20 -Compress) -ceq
        (ConvertTo-Json $scroll.Json.display.views.scrolling -Depth 20 -Compress)) 'Expected scrolling edit, unchanged sibling fields and restart required'
    Mark 'Scrolling text and color stored with restart required'
    $script:case = 'C5'
    $ntp = Patch '{"services":{"dateTime":{"ntpServers":["pool.ntp.org","time.google.com"]}}}' $scroll
    $slots = @($ntp.Json.services.dateTime.ntpServers)
    Check ($slots.Count -eq 3 -and $slots[0] -ceq 'pool.ntp.org' -and $slots[1] -ceq 'time.google.com' -and
        $slots[2] -is [string] -and $slots[2] -ceq '' -and $ntp.Restart -ceq 'true') 'Expected three NTP slots with only the first two populated'
    $booted = Rebooted (Saved $ntp) 'Use menu Restart, wait for REST startup, then use SELECT and verify REST API TEST scrolls in red.'
    Mark 'Two NTP servers persisted in three slots and scrolling verified after restart'
    $script:case = 'C6'
    Physical 'In the physical menu change FORMAT > TEMP UNIT from Fahrenheit to Celsius, confirm and exit.'
    $menu = Wait-PhysicalConfig $booted {
        param($Snapshot)
        $Snapshot.Json.display.temperatureUnit -ceq 'celsius'
    } 'the physical Celsius edit'
    Check ($menu.Rev -eq ($booted.Rev+1)) 'Expected one revision for the confirmed menu edit'
    Reject 412 revision_mismatch $menu '{}' -Tag $booted.Tag
    $script:case = 'C7'
    $restored = Saved (Patch $original $menu)
    Check ($restored.Raw -ceq $base.Raw -and $restored.Restart -ceq 'true') 'Restore differed from the full Celsius baseline'
    [void](Rebooted $restored 'Use menu Restart, wait for REST startup, then verify MATRIX CLOCK scrolls in lime.')
    Resources
    Mark 'Original brightness, scrolling and NTP restored, with Celsius'
}
function No-Leak($Response,[string[]]$Secrets) {
    foreach ($secret in $Secrets) {
        $base64 = [Convert]::ToBase64String($utf8.GetBytes('admin:' + $secret))
        $quoted = ConvertTo-Json -InputObject $secret -Compress
        Check (!$Response.Raw.Contains($base64) -and ($secret -ceq 'admin' -or !$Response.Raw.Contains($quoted))) 'Credential value found in response body'
        foreach ($value in $Response.Headers.Values) {
            Check (!$value.Contains($base64) -and ($secret -ceq 'admin' -or !$value.Contains($secret))) 'Credential value found in response header'
        }
    }
    Check ($Response.Raw -notmatch '"(?:authorization|administratorPassword|newPassword|password|salt|verifier|passwordHash|passwordVerifier|credentialVerifier)"\s*:') 'Credential field found in response body'
}
function Run-D([string]$Replacement) {
    $old = $script:password
    $script:case = 'D1'
    $before = Saved (Config)
    $invalid = Call system/password 422 -Method POST -Type application/json -SecretBody -Body '{"newPassword":""}' -Code validation_failed
    No-Leak $invalid @($old,$Replacement)
    Same $before (Config)
    Mark 'Empty password rejected'
    $script:case = 'D2'
    $body = ConvertTo-Json -Compress -InputObject @{newPassword=$Replacement}
    $changed = Call system/password 204 -Method POST -Type application/json -SecretBody -Body $body
    No-Leak $changed @($old,$Replacement)
    $script:password = $Replacement
    Mark 'Password rotation returned empty 204'
    $script:case = 'D3'
    [void](Call system 401 -Auth $old -Code unauthorized)
    Start-Sleep -Milliseconds 1250
    [void](Call system 200)
    Mark 'Old password rejected and new password accepted'
    $script:case = 'D4'
    foreach ($route in 'system','config','display','sensors','diagnostics') {
        $response = Call $route 200
        No-Leak $response @($old,$Replacement)
        if ($route -eq 'config') {
            $after = Snapshot $response
            Same $before $after
            Check ($after.Save -ceq 'saved' -and $after.Restart -ceq $before.Restart) 'Password rotation changed configuration status'
        }
    }
    Mark 'Credential isolation across GET endpoints and unchanged saved configuration'
}
function Run-E {
    $script:case = 'E1'
    Timings 'Active authentication'
    Mark 'Five timed GETs, unchanged ETag, and heap/stack diagnostics before and after'
    $script:case = 'E2'
    if ($SerialLogPath) {
        $pattern = '\[REST-DEV\] (?:Owner (?:patch|password)=\d+ ms free=\d+ min=\d+ largest=\d+ stack=\d+ B|Auth (?:default|record or rejected) verify=\d+ us request=\d+ us stack=\d+ B)'
        $samples = @(Select-String -LiteralPath $SerialLogPath -Pattern $pattern | Select-Object -Last 25)
        foreach ($sample in $samples) { Write-Host "  $($sample.Matches[0].Value)" }
        if ($samples.Count) { Mark 'Available owner/authentication timing and stack samples from the supplied log'; return }
    }
    Mark 'Firmware owner/internal timings need matching counters from -SerialLogPath' 'NOT MEASURED'
}
function Run-F {
    $script:case = 'F1'
    $before = Saved (Config)
    if ($before.Json.display.temperatureUnit -cne 'fahrenheit' -or $before.Json.display.views.time.blinkColon) {
        $before = Saved (Patch '{"display":{"temperatureUnit":"fahrenheit","views":{"time":{"blinkColon":false}}}}' $before)
    }
    Check ($before.Json.display.temperatureUnit -ceq 'fahrenheit' -and !$before.Json.display.views.time.blinkColon) 'Expected configured persistence sentinels'
    $reboot = Rebooted $before 'Use menu Restart and wait for the full startup sequence and REST listener.'
    Mark 'Saved configuration and custom password survived a new boot'
    $script:case = 'F2'
    Reject 412 revision_mismatch $reboot '{}' -Tag $before.Tag
    [void](Call system 401 -Auth 'admin' -Code unauthorized)
    Start-Sleep -Milliseconds 1250
    [void](Call system 200)
    Mark 'Previous-boot ETag and default password rejected after restart'
    $script:case = 'F3'
    Physical 'On the disposable target only, use menu Factory Reset. This erases settings and the custom password. Wait for REST startup.'
    [void](Call config 401 -Code unauthorized)
    Start-Sleep -Milliseconds 1250
    $script:password = 'admin'
    $reset = Saved (Config)
    Check ($reset.Boot -cne $reboot.Boot -and $reset.Json.display.temperatureUnit -ceq 'celsius' -and
        $reset.Json.display.views.time.blinkColon -eq $true -and $reset.Restart -ceq 'false') 'Factory defaults or new boot ETag missing'
    Mark 'Custom password rejected; admin:admin, Celsius and default colon blinking restored'
}
function Accepted($Response) {
    Check ($Response.Json.status -ceq 'accepted' -and
        $Response.Json.operationId -is [ValueType] -and $Response.Json.operationId -gt 0) 'Invalid operation acceptance'
}
function Run-G {
    $script:case = 'G1'
    $before = Saved (Config)
    $body = '{"action":"next"}'
    [void](Call display/navigation 401 -Method POST -Type application/json -Body $body -NoAuth -Code unauthorized)
    [void](Call display/navigation 422 -Method POST -Type application/json -Body '{"action":"previous"}' -Code validation_failed)
    Same $before (Config)
    Mark 'Unauthenticated and unsupported navigation rejected'
    Physical 'Leave settings, dismiss any overlay and ensure the awake display has at least two eligible views.'
    $script:case = 'G2'
    $display = (Call display 200).Json
    $next = (Call display/navigation 200 -Method POST -Type application/json -Body $body).Json
    Check ($next.mode -ceq 'manual' -and $next.viewId -and !$next.brightnessOverlay) 'Expected an unblocked manual view'
    Write-Host "  Display snapshot was $($display.viewId), navigation selected $($next.viewId)"
    Same $before (Config)
    Physical 'Verify the display responded as it does for physical next-view navigation.'
    Mark 'Navigation returned the resulting display state and preserved configuration'
    $script:case = 'G3'
    Physical 'Open the physical settings menu and leave it open.'
    [void](Call display/navigation 409 -Method POST -Type application/json -Body $body -Code operation_conflict)
    Same $before (Config)
    Physical 'Exit the settings menu.'
    Mark 'Settings modal blocked REST navigation'
}
function Run-H {
    $script:case = 'H1'
    $before = Saved (Config)
    $body = '{"confirm":"restart"}'
    [void](Call system/restart 401 -Method POST -Type application/json -Body $body -NoAuth -Code unauthorized)
    [void](Call system/restart 422 -Method POST -Type application/json -Body '{}' -Code validation_failed)
    Same $before (Config)
    Mark 'Unauthenticated and unconfirmed restart rejected'
    $script:case = 'H2'
    $original = $before.Json.display.views.time.blinkColon
    $change = ConvertTo-Json -Depth 6 -Compress @{display=@{views=@{time=@{blinkColon=(!$original)}}}}
    $pending = Patch $change $before
    Check ($pending.Save -ceq 'pending') 'Expected a deferred save before REST restart'
    Accepted (Call system/restart 202 -Method POST -Type application/json -Body $body)
    $restarted = Rebooted $pending 'Wait for the REST-requested reboot to finish and the listener to start.'
    $restore = ConvertTo-Json -Depth 6 -Compress @{display=@{views=@{time=@{blinkColon=$original}}}}
    $restored = Saved (Patch $restore $restarted)
    Check ($restored.Raw -ceq $before.Raw) 'Expected original configuration after restoration'
    Mark 'HTTP 202 received, pending setting and credentials survived restart, setting restored'
}
function Run-I {
    $script:case = 'I1'
    $before = Saved (Config)
    $body = '{"confirm":"factory-reset"}'
    [void](Call system/factory-reset 401 -Method POST -Type application/json -Body $body -NoAuth -Code unauthorized)
    [void](Call system/factory-reset 422 -Method POST -Type application/json -Body '{}' -Code validation_failed)
    [void](Call system/factory-reset 422 -Method POST -Type application/json -Body '{"confirm":true}' -Code validation_failed)
    [void](Call system/factory-reset 422 -Method POST -Type application/json -Body '{"confirm":"no","confirm":"factory-reset"}' -Code validation_failed)
    Same $before (Config)
    Mark 'Unauthenticated and invalid factory reset requests rejected'
    $script:case = 'I2'
    Physical 'Confirm this is a disposable target. If you type YES, REST Factory Reset will erase settings and stored Wi-Fi and administrator credentials.'
    Accepted (Call system/factory-reset 202 -Method POST -Type application/json -Body $body)
    Physical 'Wait for the REST-requested factory reset and reboot to finish and the listener to start.'
    [void](Call config 401 -Code unauthorized)
    $script:password = 'admin'
    $reset = Config
    Check ($reset.Boot -cne $before.Boot -and $reset.Save -ceq 'saved' -and $reset.Restart -ceq 'false' -and
        $reset.Json.display.temperatureUnit -ceq 'celsius' -and $reset.Json.display.views.time.blinkColon -eq $true) 'Expected saved Wokwi factory defaults and a new boot'
    Mark 'HTTP 202 received and reset restored Wokwi defaults and default authentication'
}
function Wait-JBoot($Before) {
    $timer = [Diagnostics.Stopwatch]::StartNew()
    while ($timer.Elapsed.TotalSeconds -lt $TimeoutSeconds) {
        $remaining = [int][Math]::Ceiling($TimeoutSeconds - $timer.Elapsed.TotalSeconds)
        if ($remaining -lt 1) { break }
        $response = Call config 200 -BootProbe -RequestTimeoutSeconds $remaining
        if ($response) {
            $snapshot = Snapshot $response
            if ($snapshot.Boot -cne $Before.Boot) { return $snapshot }
        }
        Start-Sleep -Milliseconds 250
    }
    Check $false 'Timed out waiting for a new boot and REST listener after factory reset'
}
function Check-JConfig($Before,$After,[switch]$SettingChanged) {
    Check ($After.Boot -ceq $Before.Boot -and $After.Restart -ceq $Before.Restart) 'Unexpected reboot or restart requirement in Group J'
    Check ($After.Save -cne 'failed') 'Device reported a configuration save failure'
    $expected = $Before.Raw | ConvertFrom-Json
    $location = $After.Json.device.location
    $delta = 0
    if ($SettingChanged) {
        $expected.display.views.time.blinkColon = !$expected.display.views.time.blinkColon
        $delta = 1
    } elseif ($null -eq $expected.device.location.latitude -and $null -eq $expected.device.location.longitude -and
        $null -ne $location.latitude -and $null -ne $location.longitude) {
        foreach ($field in 'name','latitude','longitude') { $expected.device.location.$field = $location.$field }
        $delta = 1
    }
    Check ($After.Rev -eq ($Before.Rev + $delta)) 'Unexpected configuration revision during Group J'
    if ($delta -eq 0) { Same $Before $After }
    else {
        Check ($Before.Tag -cne $After.Tag -and (ConvertTo-Json $expected -Depth 20 -Compress) -ceq
            (ConvertTo-Json $After.Json -Depth 20 -Compress)) 'Unexpected configuration change during Group J'
    }
}
function Wait-JSaved($Expected) {
    $timer = [Diagnostics.Stopwatch]::StartNew()
    while ($Expected.Save -cne 'saved') {
        Check ($Expected.Save -ceq 'pending') 'Device reported a configuration save failure'
        Check ($timer.Elapsed.TotalSeconds -lt $SaveTimeoutSeconds) 'Timed out waiting for Group J deferred save'
        Start-Sleep -Milliseconds 500
        $remaining = [int][Math]::Ceiling($SaveTimeoutSeconds - $timer.Elapsed.TotalSeconds)
        Check ($remaining -gt 0) 'Timed out waiting for Group J deferred save'
        $after = Snapshot (Call config 200 -RequestTimeoutSeconds ([Math]::Min($remaining,$TimeoutSeconds)))
        Check-JConfig $Expected $after
        $Expected = $after
    }
    $Expected
}
function Run-J {
    $script:case = 'J-startup'
    $before = Config
    Write-Host 'Group J erases settings and stored Wi-Fi and administrator credentials. Use a disposable Wokwi instance only.'
    Check ((Read-Host 'Type YES to send factory reset or press Enter to stop') -ceq 'YES') 'Factory reset not confirmed'
    Accepted (Call system/factory-reset 202 -Method POST -Type application/json -Body '{"confirm":"factory-reset"}')
    $script:password = 'admin'
    $startup = Wait-JBoot $before
    Resources -AllowZero
    Check ($startup.Save -ceq 'saved' -and $startup.Restart -ceq 'false' -and
        $startup.Json.display.temperatureUnit -ceq 'celsius' -and $startup.Json.display.views.time.blinkColon -eq $true -and
        $startup.Json.services.weather.enabled -eq $true) 'Expected saved Wokwi factory defaults with weather enabled'
    Write-Host "  First configuration location resolved: $($null -ne $startup.Json.device.location.latitude)"
    Mark 'New boot and startup resource sample captured without waiting for weather'

    $script:case = 'J-save'
    $base = Config
    Check-JConfig $startup $base
    $changed = Patch '{"display":{"views":{"time":{"blinkColon":false}}}}' $base
    Check-JConfig $base $changed -SettingChanged
    Check ($changed.Save -ceq 'pending') 'Expected a deferred save after the Group J mutation'
    Resources -AllowZero
    $saved = Wait-JSaved $changed
    Mark 'Configuration mutation persisted'

    $script:case = 'J-restore'
    $current = Config
    Check-JConfig $saved $current
    $restored = Patch '{"display":{"views":{"time":{"blinkColon":true}}}}' $current
    Check-JConfig $current $restored -SettingChanged
    $latest = Wait-JSaved $restored
    Mark 'Original setting restored and persisted'

    $script:case = 'J-stable'
    $timer = [Diagnostics.Stopwatch]::StartNew()
    $ready = $false
    while ($timer.Elapsed.TotalSeconds -lt $SaveTimeoutSeconds) {
        $remaining = [int][Math]::Ceiling($SaveTimeoutSeconds - $timer.Elapsed.TotalSeconds)
        if ($remaining -lt 1) { break }
        $after = Snapshot (Call config 200 -RequestTimeoutSeconds ([Math]::Min($remaining,$TimeoutSeconds)))
        Check-JConfig $latest $after
        $latest = $after
        $remaining = [int][Math]::Ceiling($SaveTimeoutSeconds - $timer.Elapsed.TotalSeconds)
        if ($remaining -lt 1) { break }
        $weather = (Call sensors 200 -RequestTimeoutSeconds ([Math]::Min($remaining,$TimeoutSeconds))).Json.weather
        if ($latest.Save -ceq 'saved' -and $null -ne $latest.Json.device.location.latitude -and
            $null -ne $latest.Json.device.location.longitude -and $weather.status -ceq 'valid') {
            $ready = $true
            break
        }
        Start-Sleep -Milliseconds 500
    }
    Check $ready 'Timed out waiting for persisted location and a valid weather observation'
    Resources -AllowZero
    Mark 'Settled resource sample captured with saved location, saved setting and valid weather'

    $script:case = 'J-overlap'
    if ($SerialLogPath) {
        $pattern = '\[LOCATION\].*(?:Resolved location persisted|Persistence heap:|Save failed|Lookup stopped).*|\[SETTINGS\] Save failed.*|\[WEATHER\].*(?:state: (?:resolving|retrieving|ready)|First observation:|Request failed).*|\[REST-DEV\].*(?:server started|Owner patch=|Auth ).*'
        Write-Host '  Recent serial markers from the supplied capture. Match the reboot and UTC request times before using these as overlap evidence.'
        Get-Content -LiteralPath $SerialLogPath -Tail 400 |
            Select-String -Pattern $pattern |
            Select-Object -Last 30 |
            ForEach-Object { Write-Host "  $($_.Line)" }
    }
    Mark 'Overlap requires matching serial and HTTP evidence from this boot' 'NOT MEASURED'
}
$exitStatus = 0
$tempBody = $null
try {
    Check ($Api.IsAbsoluteUri -and $Api.Scheme -in @('http','https') -and !$Api.UserInfo -and !$Api.Query -and
        !$Api.Fragment -and $Api.AbsolutePath.TrimEnd('/') -ceq '/api/v1') 'Supply an HTTP(S) API base ending in /api/v1 with no credentials, query or fragment'
    Check ($Api.IsLoopback -or $AllowNonLoopback) 'Use the localhost forward or specify -AllowNonLoopback for a trusted test address'
    $apiBase = $Api.AbsoluteUri.TrimEnd('/')
    $curl = (Get-Command curl.exe -CommandType Application).Source
    $tempBody = Join-Path ([IO.Path]::GetTempPath()) ('matrix-clock-' + [guid]::NewGuid() + '.json')
    if ($Credential) {
        Check ($Credential.UserName -ceq 'admin') 'Current username must be admin'
        $script:password = $Credential.GetNetworkCredential().Password
        Check ($script:password -cmatch '\A[\x20-\x7e]{1,64}\z') 'Current password must contain 1-64 printable ASCII characters'
    }
    if ($Group -in @('D','All')) {
        Check ($null -ne $NewCredential -and $NewCredential.UserName -ceq 'admin') 'Supply -NewCredential as a secure-string PSCredential for admin'
        $replacement = $NewCredential.GetNetworkCredential().Password
        Check ($replacement -cmatch '\A[\x20-\x7e]{1,64}\z' -and $replacement -cne 'admin' -and
            $replacement -cne $script:password) 'Supply a different disposable password of 1-64 printable ASCII characters'
    }
    if ($Group -eq 'F') { Check ($script:password -cne 'admin') 'Standalone F requires -Credential with the active custom password' }
    if ($Group -eq 'I') { Check ($script:password -cne 'admin') 'Group I requires -Credential with the active custom password' }
    if ($SerialLogPath) { Check (Test-Path -LiteralPath $SerialLogPath -PathType Leaf) 'Serial log file does not exist' }
    $selection = if ($Group -eq 'All') { @('A','B','C','D','E','F') } else { @($Group) }
    foreach ($letter in $selection) {
        Write-Host ([Environment]::NewLine + "Group $letter")
        switch ($letter) {
            A { Run-A }
            B { Run-B }
            C { Run-C }
            D {
                if ($Group -eq 'All') {
                    $script:case = 'E-baseline'
                    Timings 'Pre-rotation authentication'
                    Mark 'Pre-rotation timing and resources'
                }
                Run-D $replacement
            }
            E { Run-E }
            F { Run-F }
            G { Run-G }
            H { Run-H }
            I { Run-I }
            J { Run-J }
        }
    }
} catch {
    $exitStatus = 1
    $detail = if ($_.Exception -is [Management.Automation.RuntimeException] -and $_.FullyQualifiedErrorId -ceq $_.Exception.Message) {
        $_.Exception.Message
    } else {
        "Unexpected $($_.Exception.GetType().Name) at script line $($_.InvocationInfo.ScriptLineNumber)."
    }
    Mark $detail 'FAIL'
    Write-Host 'Stopped. Inspect target state before repeating a mutation or reset.'
} finally {
    $script:password = $null
    $replacement = $null
    if ($tempBody) { [IO.File]::Delete($tempBody) }
    Write-Host ([Environment]::NewLine + 'Acceptance summary')
    $rows | Format-Table -AutoSize -Wrap | Out-Host
}
exit $exitStatus
