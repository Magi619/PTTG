# =====================================================
# Gaming PC - USB & PCIe Power Optimization
# Compatible with PowerShell 7
# Run PowerShell as Administrator
# =====================================================

$ErrorActionPreference = "Stop"

# Exact Windows Power Setting GUIDs
$USB_SUB       = "2a737441-1930-4402-8d77-b2bebba308a3"
$USB_SELECTIVE = "48e6b7a6-50f5-4782-a5d4-53bb8f07e226"
$USB3_LPM      = "d4e98f31-5ffe-4ce1-be31-1b38b384c009"

$PCIE_SUB      = "501a4d13-42af-4429-9fd1-a8218c268e20"
$PCIE_ASPM     = "ee12f906-d277-404b-b6da-e5fa1a576df5"

# Check Administrator privileges
$IsAdmin = ([Security.Principal.WindowsPrincipal]::new(
    [Security.Principal.WindowsIdentity]::GetCurrent()
)).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)

if (-not $IsAdmin) {
    throw "Please run PowerShell as Administrator."
}

# Safely execute powercfg and detect errors
function Invoke-PowerCfg {
    param(
        [string[]]$Arguments,
        [string]$Description
    )

    $Result = & powercfg @Arguments 2>&1

    if ($LASTEXITCODE -ne 0) {
        throw "$Description failed: $($Result -join ' ')"
    }

    Write-Host "[OK] $Description" -ForegroundColor Green
}

# Detect active plan
$Active = & powercfg /getactivescheme 2>&1

if ($LASTEXITCODE -ne 0) {
    throw "Unable to read active power plan."
}

$PlanGUID = [regex]::Match(
    ($Active -join " "),
    '[a-fA-F0-9-]{36}'
).Value

if (-not $PlanGUID) {
    throw "Power plan GUID not found."
}

Write-Host ""
Write-Host "Active Power Plan:" -ForegroundColor Cyan
$Active | Write-Host

# Make hidden settings visible
Invoke-PowerCfg @(
    "/attributes", $USB_SUB, $USB_SELECTIVE, "-ATTRIB_HIDE"
) "Show USB Selective Suspend setting"

Invoke-PowerCfg @(
    "/attributes", $USB_SUB, $USB3_LPM, "-ATTRIB_HIDE"
) "Show USB 3 LPM setting"

# Disable USB Selective Suspend (AC)
Invoke-PowerCfg @(
    "/setacvalueindex", $PlanGUID, $USB_SUB, $USB_SELECTIVE, "0"
) "Disable USB Selective Suspend"

# Disable USB 3 Link Power Management (AC)
Invoke-PowerCfg @(
    "/setacvalueindex", $PlanGUID, $USB_SUB, $USB3_LPM, "0"
) "Disable USB 3 Link Power Management"

# Disable PCIe ASPM (AC)
Invoke-PowerCfg @(
    "/setacvalueindex", $PlanGUID, $PCIE_SUB, $PCIE_ASPM, "0"
) "Disable PCIe Link State Power Management"

# Apply settings
Invoke-PowerCfg @(
    "/setactive", $PlanGUID
) "Apply current power plan"

# Verify actual settings
Write-Host ""
Write-Host "========== USB VERIFICATION ==========" -ForegroundColor Cyan
& powercfg /query $PlanGUID $USB_SUB

if ($LASTEXITCODE -ne 0) {
    throw "USB verification failed."
}

Write-Host ""
Write-Host "========== PCIe VERIFICATION ==========" -ForegroundColor Cyan
& powercfg /query $PlanGUID $PCIE_SUB

if ($LASTEXITCODE -ne 0) {
    throw "PCIe verification failed."
}

Write-Host ""
Write-Host "All commands completed. Check the AC indexes above." -ForegroundColor Green
Write-Host "Expected AC index for all three settings: 0x00000000" -ForegroundColor Yellow
