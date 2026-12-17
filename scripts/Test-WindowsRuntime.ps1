param(
    [Parameter(Mandatory)][string]$Dist,
    [string]$Msi,
    [string]$Archive
)

$ErrorActionPreference = 'Stop'
$Dist = (Resolve-Path -LiteralPath $Dist).Path
$runtimePattern = '^(msvcp|vcruntime|concrt|vccorlib)\d\w*\.dll$'
$runtime = Get-ChildItem -LiteralPath $Dist -File | Where-Object { $_.Name -match $runtimePattern }

function Get-PeHeaders([string]$Path) {
    $reader = [System.Reflection.PortableExecutable.PEReader]::new([IO.File]::OpenRead($Path))
    try { return $reader.PEHeaders }
    finally { $reader.Dispose() }
}

$app = Get-PeHeaders "$Dist/Muffin.exe"
$toolset = [version]::new($app.PEHeader.MajorLinkerVersion, $app.PEHeader.MinorLinkerVersion)
foreach ($dll in $runtime) {
    if ((Get-PeHeaders $dll.FullName).CoffHeader.Machine -ne $app.CoffHeader.Machine) {
        throw "Wrong runtime architecture for $($dll.Name)"
    }
    $version = $dll.VersionInfo
    if ([version]::new($version.FileMajorPart, $version.FileMinorPart) -lt $toolset) {
        throw "$($dll.Name) $($version.FileVersion) is older than the MSVC toolset $toolset"
    }
}

# Both entry points use the same Qt and CRT. The CLI waits on stdin, so its
# loaded modules can be inspected without opening an editor or racing --version.
$start = [Diagnostics.ProcessStartInfo]::new("$Dist/muffin-mmdc.exe", '-i - -o -')
$start.UseShellExecute = $false
$start.CreateNoWindow = $true
$start.RedirectStandardInput = $true
$process = [Diagnostics.Process]::Start($start)
try {
    $deadline = [DateTime]::UtcNow.AddSeconds(20)
    do {
        Start-Sleep -Milliseconds 100
        $process.Refresh()
        if ($process.HasExited) { throw "muffin-mmdc exited early with $($process.ExitCode)" }
        $loaded = $process.Modules | Where-Object { $_.ModuleName -match $runtimePattern }
        if ($loaded.ModuleName -contains 'msvcp140.dll' -and $loaded.ModuleName -contains 'vcruntime140.dll') {
            break
        }
        if ([DateTime]::UtcNow -ge $deadline) { throw 'Timed out waiting for the MSVC runtime' }
    } while ($true)
    foreach ($module in $loaded) {
        if ([IO.Path]::GetDirectoryName($module.FileName) -ne $Dist) {
            throw "Loaded an external MSVC runtime: $($module.FileName)"
        }
    }
    Write-Host "Loaded from $Dist - $($loaded.ModuleName -join ', ')"
} finally {
    if (!$process.HasExited) { $process.Kill() }
    $process.Dispose()
}

if (!$Msi -and !$Archive) { return }

# Check the actual packaged bytes, including the MSI's embedded cabinet.
$temp = [IO.Directory]::CreateTempSubdirectory('Muffin-runtime-')
try {
    wix msi decompile $Msi -o "$temp/package.wxs" -x "$temp/msi"
    if ($LASTEXITCODE) { throw 'Could not extract the MSI' }
    & "$env:ProgramFiles/7-Zip/7z.exe" x $Archive "-o$temp/portable" $runtime.Name
    if ($LASTEXITCODE) { throw 'Could not extract the portable runtime' }
    foreach ($dll in $runtime) {
        $hash = (Get-FileHash -LiteralPath $dll.FullName).Hash
        foreach ($path in "$temp/msi/File/CrtFile_$($dll.Name)", "$temp/portable/$($dll.Name)") {
            if ((Get-FileHash -LiteralPath $path).Hash -ne $hash) {
                throw "Packaged runtime differs from dist: $path"
            }
        }
    }
} finally {
    $temp.Delete($true)
}
