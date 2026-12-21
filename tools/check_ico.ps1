Add-Type -AssemblyName System.Drawing
$icon = New-Object System.Drawing.Icon('E:\source\prjs\scheda\resources\scheda_icon.ico')
Write-Output ('valid ICO: ' + $icon.Width + 'x' + $icon.Height)
$icon.Dispose()
