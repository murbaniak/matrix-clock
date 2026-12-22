
param(
    [string]$Port = "COM3",
    [string]$Environment = "esp32dev",
    [int]$ExpectedSchema = 24,
    [string]$OutputRoot = "$env:LOCALAPPDATA\MatrixClock\Deployments"
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version Latest

# ------------------------------------------------------------
# Configuration
# ------------------------------------------------------------

$Repo = Split-Path -Parent $PSScriptRoot

$PioRoot = Join-Path $env:USERPROFILE ".platformio"
$Python = Join-Path $PioRoot "penv\Scripts\python.exe"
$Esptool = Join-Path $PioRoot "packages\tool-esptoolpy\esptool.py"
$MkLittleFS = Join-Path $PioRoot "packages\tool-mklittlefs\mklittlefs.exe"

$BuildImage = Join-Path $Repo ".pio\build\$Environment\littlefs.bin"

$FsAddress = 0x3D0000
$FsSize = 131072
$BlockSize = 4096
$PageSize = 256

$WebAssets = @(
    "app.js.gz",
    "index.html.gz",
    "provision.html.gz",
    "styles.css.gz"
)

$Timestamp = Get-Date -Format "yyyyMMdd-HHmmss"
$RunId = "$Timestamp-$([guid]::NewGuid().ToString('N').Substring(0,8))"
$WorkDir = Join-Path $OutputRoot $RunId

$Venv = Join-Path $OutputRoot "venv"
$VenvPython = Join-Path $Venv "Scripts\python.exe"

# ------------------------------------------------------------
# Helpers
# ------------------------------------------------------------

function Write-Step {
    param([string]$Message)

    Write-Host ""
    Write-Host "=== $Message ===" -ForegroundColor Cyan
}

function Write-Pass {
    param([string]$Message)

    Write-Host "PASS: $Message" -ForegroundColor Green
}

function Invoke-Checked {
    param(
        [string]$Executable,
        [string[]]$Arguments
    )

    & $Executable @Arguments

    if ($LASTEXITCODE -ne 0) {
        throw "Command failed ($LASTEXITCODE): $Executable"
    }
}

function Get-SHA256 {
    param([string]$Path)

    return (Get-FileHash $Path -Algorithm SHA256).Hash
}

function Assert-Hash {
    param(
        [string]$Expected,
        [string]$Actual
    )

    if ((Get-SHA256 $Expected) -ne (Get-SHA256 $Actual)) {
        throw "Hash mismatch: $Actual"
    }
}

function Get-Inventory {
    param([string]$Directory)

    $Root = (Resolve-Path $Directory).Path

    Get-ChildItem $Root -Recurse -File -Force |
        ForEach-Object {
            $_.FullName.Substring($Root.Length + 1)
        } |
        Sort-Object
}

function Assert-DirectoryMatch {
    param(
        [string]$Expected,
        [string]$Actual
    )

    $ExpectedFiles = @(Get-Inventory $Expected)
    $ActualFiles = @(Get-Inventory $Actual)

    if (Compare-Object $ExpectedFiles $ActualFiles) {
        throw "File inventory mismatch: $Actual"
    }

    foreach ($Relative in $ExpectedFiles) {
        Assert-Hash `
            (Join-Path $Expected $Relative) `
            (Join-Path $Actual $Relative)

        Write-Pass $Relative
    }
}

# ------------------------------------------------------------
# Main
# ------------------------------------------------------------

$LocationPushed = $false

try {
    Write-Step "Preflight checks"

    foreach ($Path in @(
        $Python,
        $Esptool,
        $MkLittleFS,
        $BuildImage
    )) {
        if (-not (Test-Path $Path -PathType Leaf)) {
            throw "Required file missing: $Path"
        }
    }

    if ((Get-Item $BuildImage).Length -ne $FsSize) {
        throw "Unexpected build filesystem image size"
    }

    Write-Pass "Required tools and build image available"

    New-Item -ItemType Directory -Force -Path $OutputRoot |
        Out-Null

    New-Item -ItemType Directory -Path $WorkDir |
        Out-Null

    foreach ($Directory in @(
        "original",
        "staging",
        "merged",
        "verified"
    )) {
        New-Item -ItemType Directory `
            -Path (Join-Path $WorkDir $Directory) |
            Out-Null
    }

    Copy-Item $BuildImage `
        (Join-Path $WorkDir "littlefs-build.bin")

    Assert-Hash $BuildImage `
        (Join-Path $WorkDir "littlefs-build.bin")

    # --------------------------------------------------------
    # Python recovery tooling
    # --------------------------------------------------------

    Write-Step "Prepare LittleFS extraction tooling"

    if (-not (Test-Path $VenvPython)) {
        Invoke-Checked $Python @(
            "-m", "venv", $Venv
        )
    }

    Invoke-Checked $VenvPython @(
        "-m", "pip", "install",
        "--disable-pip-version-check",
        "littlefs-python==0.19.2"
    )

    Invoke-Checked $VenvPython @(
        "-c",
        "import littlefs; print('LittleFS:', littlefs.__LFS_VERSION__); print('Disk format:', littlefs.__LFS_DISK_VERSION__)"
    )

    Push-Location $WorkDir
    $LocationPushed = $true

    # --------------------------------------------------------
    # Read physical partition table
    # --------------------------------------------------------

    Write-Step "Read physical partition table"

    Invoke-Checked $Python @(
        $Esptool,
        "--chip", "esp32",
        "--port", $Port,
        "--after", "no_reset",
        "read_flash",
        "0x8000",
        "0x1000",
        "partition-table.bin"
    )

    $PartitionTable = [IO.File]::ReadAllBytes(
        (Join-Path $WorkDir "partition-table.bin")
    )

    $FilesystemFound = $false

    for ($Offset = 0;
         $Offset -lt $PartitionTable.Length;
         $Offset += 32) {

        $Magic = [BitConverter]::ToUInt16(
            $PartitionTable, $Offset
        )

        if ($Magic -ne 0x50AA) {
            break
        }

        $Type = $PartitionTable[$Offset + 2]
        $Subtype = $PartitionTable[$Offset + 3]

        $Address = [BitConverter]::ToUInt32(
            $PartitionTable, ($Offset + 4)
        )

        $Size = [BitConverter]::ToUInt32(
            $PartitionTable, ($Offset + 8)
        )

        $Label = [Text.Encoding]::ASCII.GetString(
            $PartitionTable, ($Offset + 12), 16
        ).TrimEnd([char]0)

        if ($Type -eq 1 -and
            $Subtype -eq 0x82 -and
            $Label -eq "spiffs") {

            if ($Address -ne $FsAddress -or
                $Size -ne $FsSize) {

                throw "Unexpected physical filesystem geometry"
            }

            $FilesystemFound = $true
            break
        }
    }

    if (-not $FilesystemFound) {
        throw "Expected filesystem partition not found"
    }

    Write-Pass ("Filesystem address: 0x{0:X}" -f $FsAddress)
    Write-Pass "Filesystem size: $FsSize bytes"

    # --------------------------------------------------------
    # Back up physical filesystem
    # --------------------------------------------------------

    Write-Step "Back up physical LittleFS partition"

    Invoke-Checked $Python @(
        $Esptool,
        "--chip", "esp32",
        "--port", $Port,
        "--before", "no_reset",
        "--after", "no_reset",
        "read_flash",
        ("0x{0:X}" -f $FsAddress),
        "$FsSize",
        "littlefs-backup.bin"
    )

    if ((Get-Item ".\littlefs-backup.bin").Length -ne $FsSize) {
        throw "Unexpected physical backup size"
    }

    $BackupHash = Get-SHA256 ".\littlefs-backup.bin"

    Write-Pass "Physical filesystem backup"
    Write-Host "SHA256: $BackupHash"

    # --------------------------------------------------------
    # Extract physical filesystem
    # --------------------------------------------------------

    Write-Step "Extract physical filesystem"

    $Extractor = @'
from pathlib import Path
from littlefs import LittleFS, UserContext

image = Path("littlefs-backup.bin").read_bytes()

assert len(image) == 131072, "Unexpected image size"

context = UserContext(buffsize=len(image))
context.buffer[:] = image

fs = LittleFS(
    context=context,
    block_size=4096,
    block_count=32,
    read_size=256,
    prog_size=256,
    cache_size=256,
    lookahead_size=32,
    mount=False
)

fs.mount()

try:
    destination = Path("original").resolve()

    for root, dirs, files in fs.walk("/"):
        for name in files:
            relative = (
                root.rstrip("/") + "/" + name
            ).lstrip("/")

            target = (destination / relative).resolve()

            if not target.is_relative_to(destination):
                raise RuntimeError("Unsafe filesystem path")

            target.parent.mkdir(
                parents=True,
                exist_ok=True
            )

            with fs.open("/" + relative, "rb") as source:
                content = source.read()

            target.write_bytes(content)

            print(
                f"Extracted: /{relative} "
                f"({len(content)} bytes)"
            )
finally:
    fs.unmount()

print("Physical filesystem extraction complete")
'@

    Set-Content `
        -Path ".\extract_littlefs.py" `
        -Value $Extractor `
        -Encoding ASCII

    Invoke-Checked $VenvPython @(
        "extract_littlefs.py"
    )

    # --------------------------------------------------------
    # Extract newly built filesystem
    # --------------------------------------------------------

    Write-Step "Extract newly built filesystem"

    Invoke-Checked $MkLittleFS @(
        "-u", "staging",
        "-s", "$FsSize",
        "-p", "$PageSize",
        "-b", "$BlockSize",
        "littlefs-build.bin"
    )

    # --------------------------------------------------------
    # Validate configurations
    # --------------------------------------------------------

    Write-Step "Validate configuration files"

    if (-not (Test-Path ".\original\config.json")) {
        throw "Physical config.json missing"
    }

    foreach ($Name in @(
        "config.json",
        "config.backup.json"
    )) {
        $Path = Join-Path ".\original" $Name

        if (Test-Path $Path) {
            $Config = Get-Content $Path -Raw |
                ConvertFrom-Json -ErrorAction Stop

            if ($Config.schemaVersion -ne $ExpectedSchema) {
                throw "Unexpected schema version in $Name"
            }

            Write-Pass "$Name - schema $($Config.schemaVersion)"
        }
        else {
            Write-Host "Optional file absent: $Name"
        }
    }

    $BuildConfig = Get-Content ".\staging\config.json" -Raw |
        ConvertFrom-Json -ErrorAction Stop

    if ($BuildConfig.schemaVersion -ne $ExpectedSchema) {
        throw "Unexpected build configuration schema"
    }

    Write-Pass "Build configuration schema"

    # --------------------------------------------------------
    # Merge filesystem contents
    # --------------------------------------------------------

    Write-Step "Preserve configuration and update Web UI"

    foreach ($Asset in $WebAssets) {
        if (-not (Test-Path ".\staging\web\$Asset")) {
            throw "Missing build Web UI asset: $Asset"
        }
    }

    Copy-Item ".\original\*" ".\merged" -Recurse -Force

    New-Item -ItemType Directory -Force `
        -Path ".\merged\web" |
        Out-Null

    foreach ($Asset in $WebAssets) {
        Copy-Item `
            ".\staging\web\$Asset" `
            ".\merged\web\$Asset" `
            -Force
    }

    # Verify every original file not being replaced.

    foreach ($Relative in @(Get-Inventory ".\original")) {

        $Replace = $false

        foreach ($Asset in $WebAssets) {
            if ($Relative -eq "web\$Asset") {
                $Replace = $true
                break
            }
        }

        if (-not $Replace) {
            Assert-Hash `
                (Join-Path ".\original" $Relative) `
                (Join-Path ".\merged" $Relative)

            Write-Pass "Preserved: $Relative"
        }
    }

    foreach ($Asset in $WebAssets) {
        Assert-Hash `
            ".\staging\web\$Asset" `
            ".\merged\web\$Asset"

        Write-Pass "Updated: web\$Asset"
    }

    # --------------------------------------------------------
    # Create deployment image
    # --------------------------------------------------------

    Write-Step "Create deployment image"

    Invoke-Checked $MkLittleFS @(
        "-c", "merged",
        "-s", "$FsSize",
        "-p", "$PageSize",
        "-b", "$BlockSize",
        "deployment.bin"
    )

    if ((Get-Item ".\deployment.bin").Length -ne $FsSize) {
        throw "Unexpected deployment image size"
    }

    Write-Pass "Deployment image size"

    # --------------------------------------------------------
    # Independently verify deployment image
    # --------------------------------------------------------

    Write-Step "Verify deployment image"

    Invoke-Checked $MkLittleFS @(
        "-u", "verified",
        "-s", "$FsSize",
        "-p", "$PageSize",
        "-b", "$BlockSize",
        "deployment.bin"
    )

    Assert-DirectoryMatch ".\merged" ".\verified"

    if ((Get-SHA256 ".\littlefs-backup.bin") -ne $BackupHash) {
        throw "Original physical backup modified"
    }

    Write-Pass "Original backup integrity"

    $DeploymentHash = Get-SHA256 ".\deployment.bin"

    $DeploymentImage = Join-Path $WorkDir "deployment.bin"
    $BackupImage = Join-Path $WorkDir "littlefs-backup.bin"

    # --------------------------------------------------------
    # Generate deployment manifest
    # --------------------------------------------------------

    $Manifest = [ordered]@{
        timestamp = (Get-Date).ToString("o")
        environment = $Environment
        port = $Port
        schemaVersion = $ExpectedSchema
        filesystemAddress = ("0x{0:X}" -f $FsAddress)
        filesystemSize = $FsSize
        blockSize = $BlockSize
        pageSize = $PageSize
        backupSHA256 = $BackupHash
        deploymentSHA256 = $DeploymentHash
        buildImageSHA256 = (
            Get-SHA256 ".\littlefs-build.bin"
        )
        files = @(
            foreach ($Relative in @(Get-Inventory ".\verified")) {
                $Path = Join-Path ".\verified" $Relative

                [ordered]@{
                    path = $Relative
                    size = (Get-Item $Path).Length
                    sha256 = (Get-SHA256 $Path)
                }
            }
        )
    }

    $Manifest |
        ConvertTo-Json -Depth 8 |
        Set-Content ".\deployment-manifest.json" -Encoding UTF8

    # --------------------------------------------------------
    # Print deployment instructions
    # --------------------------------------------------------

    Write-Host ""
    Write-Host "============================================" `
        -ForegroundColor Green
    Write-Host " DEPLOYMENT IMAGE VERIFIED SUCCESSFULLY" `
        -ForegroundColor Green
    Write-Host "============================================" `
        -ForegroundColor Green

    Write-Host ""
    Write-Host "Working directory: $WorkDir"
    Write-Host "Original backup:   $BackupImage"
    Write-Host "Deployment image:  $DeploymentImage"
    Write-Host "Backup SHA256:     $BackupHash"
    Write-Host "Deployment SHA256: $DeploymentHash"

    Write-Host ""
    Write-Host "Firmware upload command:"
    Write-Host "pio run -e $Environment -t upload --upload-port $Port"

    Write-Host ""
    Write-Host "Filesystem upload command:"
    Write-Host ('& "{0}" "{1}" --chip esp32 --port {2} write_flash 0x{3:X} "{4}"' -f `
        $Python, $Esptool, $Port, $FsAddress, $DeploymentImage)

    Write-Host ""
    Write-Host "Filesystem rollback command:"
    Write-Host ('& "{0}" "{1}" --chip esp32 --port {2} write_flash 0x{3:X} "{4}"' -f `
        $Python, $Esptool, $Port, $FsAddress, $BackupImage)

    Write-Host ""
    Write-Host "No firmware or filesystem image has been flashed."
    Write-Host "ESP32 may remain in bootloader mode until reset."
}
catch {
    Write-Host ""
    Write-Host "DEPLOYMENT PREPARATION FAILED" `
        -ForegroundColor Red

    Write-Host $_.Exception.Message `
        -ForegroundColor Red

    Write-Host "Diagnostic files retained in: $WorkDir"

    throw
}
finally {
    if ($LocationPushed) {
        Pop-Location
    }
}
