param([int]$Port = 8765)
$conns = Get-NetTCPConnection -LocalPort $Port -ErrorAction SilentlyContinue
if ($null -eq $conns) { Write-Host "no listener on port $Port"; exit 0 }
$procIds = $conns | Select-Object -ExpandProperty OwningProcess | Sort-Object -Unique
foreach ($procId in $procIds) {
    try {
        Stop-Process -Id $procId -Force -ErrorAction Stop
        Write-Host "killed pid $procId (was on port $Port)"
    } catch {
        Write-Host "failed to kill pid ${pid}: $_"
    }
}
