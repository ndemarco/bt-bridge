# btb.ps1 — Windows companion for bt-bridge. See bt-bridge spec §8.
#
# Auto-detects the bt-bridge CDC port and forwards `btb <args>` to it.
# Usage examples:
#   .\btb.ps1 list
#   .\btb.ps1 pair
#   .\btb.ps1 remove 0
#   .\btb.ps1 bootmode simple
#   .\btb.ps1 clearall
param([Parameter(ValueFromRemainingArguments)]$args)

$port = Get-PnpDevice -Class Ports |
    Where-Object FriendlyName -like '*bt-bridge*' |
    ForEach-Object { ($_.FriendlyName -split '\(|\)')[1] }

if (-not $port) {
    Write-Error 'bt-bridge CDC port not found. Is the device plugged in (Rich mode)?'
    exit 1
}

$sp = New-Object System.IO.Ports.SerialPort $port, 115200, 'None', 8, 'One'
$sp.NewLine     = "`r`n"
$sp.ReadTimeout = 2000
$sp.Open()

$sp.WriteLine('btb ' + ($args -join ' '))
try {
    while ($true) { Write-Output $sp.ReadLine() }
} catch {
    # ReadTimeout — end of response
}
$sp.Close()
