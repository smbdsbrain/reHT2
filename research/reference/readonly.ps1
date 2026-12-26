# Use fresh, disposable copies only. Never apply ACLs to an installation.
param([Parameter(Mandatory=$true)][ValidatePattern('^[a-z0-9]+$')][string]$Stage)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '../..')).Path
Push-Location -LiteralPath $root
$original = @{}
$editions = @('gog','steam')
try {
    foreach ($edition in $editions) {
        python research/ref_inputs.py prepare $edition $Stage
        if ($LASTEXITCODE) { throw "Cannot create isolated $edition stage" }
        $folder = (Resolve-Path -LiteralPath ".local/ref0/$edition/$Stage/game").Path
        $acl = Get-Acl -LiteralPath $folder
        $original[$folder] = Get-Acl -LiteralPath $folder
        $sid = [System.Security.Principal.WindowsIdentity]::GetCurrent().User
        $rule = [System.Security.AccessControl.FileSystemAccessRule]::new(
            $sid, 'Write', 'ContainerInherit, ObjectInherit', 'None', 'Deny')
        $acl.AddAccessRule($rule)
        Set-Acl -LiteralPath $folder -AclObject $acl
        # Both tests are non-truncating. Failure to enforce the restriction aborts.
        foreach ($item in @('write-test.tmp','TRUCK.INI','ENV/write-test.tmp')) {
            $mode = if ($item -eq 'TRUCK.INI') { 'Open' } else { 'CreateNew' }
            try {
                $stream = [System.IO.File]::Open((Join-Path $folder $item), $mode, 'Write')
                $stream.Dispose()
                throw "Unexpected write access to $item"
            } catch [System.UnauthorizedAccessException] {
                Write-Output "$edition $item write denied"
            }
        }
    }
    foreach ($bits in @('x86','x64')) {
        $out = ".local/ref0/$Stage-$bits.json"
        python research/ref_compare.py "build/Windows/headless-$bits/Release/reht2_replay.exe" $Stage --out $out
        if ($LASTEXITCODE) { throw "Replay failed for $bits" }
    }
} finally {
    try {
        foreach ($folder in $original.Keys) {
            Set-Acl -LiteralPath $folder -AclObject $original[$folder] -ErrorAction Continue
        }
    } finally {
        Pop-Location
    }
}
foreach ($edition in $editions) {
    python "$root/research/ref_inputs.py" audit $edition $Stage
    if ($LASTEXITCODE) { throw "Audit failed for $edition" }
}
