param(
    [string]$BuildDirectory = 'build/windows',
    [ValidateRange(1, 128)]
    [int]$Parallel = 4,
    [switch]$PromoteOnly
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$output = Join-Path $root 'build'
$versions = Join-Path $output 'versions'
$latest = Join-Path $output 'latest'
$runId = [guid]::NewGuid().ToString('N')
$stage = Join-Path $versions ".stage-$runId"
$candidate = Join-Path $output ".latest-$runId"
$previous = Join-Path $output ".previous-$runId"
$commitFile = 'BUILD-COMMIT.txt'
$inventoryFile = 'BUILD-INVENTORY.txt'

function Invoke-Checked([string]$Program, [string[]]$Arguments) {
    & $Program @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Program exited with code $LASTEXITCODE." }
}

function Remove-StagingDirectory([string]$Path) {
    if (Test-Path -LiteralPath $Path) {
        $resolved = (Resolve-Path -LiteralPath $Path).Path
        if ($resolved -ne $Path -or !$resolved.StartsWith("$output\", [StringComparison]::OrdinalIgnoreCase)) {
            throw "Unexpected staging path '$resolved'."
        }
        Remove-Item -LiteralPath $resolved -Recurse -Force
    }
}

function Rename-BuildDirectory([string]$Path, [string]$Destination) {
    $resolved = (Resolve-Path -LiteralPath $Path).Path
    if ($resolved -ne $Path -or !$resolved.StartsWith("$output\", [StringComparison]::OrdinalIgnoreCase) -or
        (Split-Path -Parent $resolved) -ne (Split-Path -Parent $Destination)) {
        throw "Unexpected build directory rename from '$resolved' to '$Destination'."
    }
    # Windows can briefly lock a newly copied executable while scanning it.
    for ($attempt = 1; $attempt -le 8; ++$attempt) {
        try {
            Rename-Item -LiteralPath $resolved -NewName (Split-Path -Leaf $Destination) -ErrorAction Stop
            return
        }
        catch [System.UnauthorizedAccessException], [System.IO.IOException] {
            if ($attempt -eq 8 -or (Test-Path -LiteralPath $Destination)) { throw }
            Start-Sleep -Milliseconds (150 * $attempt)
        }
    }
}

function Get-PackageInventory([string]$Directory) {
    $base = [IO.DirectoryInfo]::new($Directory)
    if (!$base.Exists -or ($base.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw "Expected a regular package directory at '$Directory'."
    }
    $entries = [System.Collections.Generic.List[string]]::new()
    $directories = [System.Collections.Generic.Stack[IO.DirectoryInfo]]::new()
    $directories.Push($base)
    while ($directories.Count -gt 0) {
        foreach ($item in $directories.Pop().EnumerateFileSystemInfos()) {
            if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) {
                throw "The package contains a redirected path '$($item.FullName)'."
            }
            if ($item -is [IO.DirectoryInfo]) {
                $directories.Push($item)
                continue
            }
            $packagePath = $item.FullName.Substring($base.FullName.Length + 1).Replace('\', '/')
            # Validate every file, including nested VST3 resources and repeated promotions.
            if ($packagePath -match '(?i)(tests?|fixtures?|screenshots?|__pycache__|[.]pdb$|[.]pyc$)' -or
                !($packagePath -match '^(uDAW\.exe|uDAWUpdate\.exe|BUILD-(COMMIT|INVENTORY)\.txt|README\.md|RHYTHM_STYLES\.md|CHANGELOG\.md|LICENSE|project-exchange\.py)$' -or
                  $packagePath -match '^languages/[a-z]{2}(-[A-Za-z]+)?\.json$' -or
                  $packagePath -match '^docs/[\w-]+\.md$' -or
                  $packagePath -cmatch '^docs/images/[a-z0-9-]+\.png$' -or
                  $packagePath -match '^licenses/[^/]+\.(txt|md|h)$' -or
                  $packagePath -match '^Plugins/Inserts/([^/]+\.vst3)/Contents/(x86_64-win/\1|Resources/(moduleinfo|udaw-capabilities)\.json)$' -or
                  $packagePath -in @(
                      'Plugins/Inserts/uDAW Spirit of Kyoto.vst3/Contents/Resources/KyotoRecordingCredits.txt',
                      'Plugins/Inserts/uDAW Reinisfjara.vst3/Contents/Resources/ReynisfjaraRecordingCredits.txt',
                      'Plugins/Inserts/uDAW Day in Tokyo.vst3/Contents/Resources/TokyoRailCredits.txt',
                      'Plugins/Inserts/uDAW Sound Meadow Pedalboard.vst3/Contents/Resources/udaw-agent.json'
                  ))) {
                throw "Unexpected or test-only portable package file '$packagePath'."
            }
            if ($item.DirectoryName -eq $base.FullName -and $item.Name -eq $inventoryFile) { continue }
            $hash = (Get-FileHash -LiteralPath $item.FullName -Algorithm SHA256).Hash
            $relative = $item.FullName.Substring($base.FullName.Length + 1)
            $entries.Add("$hash  $relative")
        }
    }
    $entries.Sort([StringComparer]::Ordinal)
    return ($entries -join "`n")
}

function Assert-Package([string]$Directory, [string]$Version, [string]$Inventory) {
    if (!(Test-Path -LiteralPath (Join-Path $Directory $inventoryFile) -PathType Leaf) -or
        (Get-PackageInventory $Directory) -cne $Inventory) {
        throw "The uDAW $Version package is incomplete or has changed at '$Directory'."
    }
    if ((Get-Item -LiteralPath (Join-Path $Directory 'uDAW.exe')).VersionInfo.ProductVersion -ne $Version) {
        throw "The packaged executable has the wrong version for uDAW $Version."
    }
}

function Assert-Source([string]$Commit) {
    $branch = (Invoke-Checked git @('branch', '--show-current'))
    if ($branch -ne 'master') { throw 'Build deployable packages from master, the default branch.' }
    if ((Invoke-Checked git @('status', '--porcelain'))) { throw 'Commit the working tree before building.' }
    if ((Invoke-Checked git @('rev-parse', 'HEAD')) -ne $Commit) { throw 'The source commit changed during the build.' }
}

Push-Location -LiteralPath $root
try {
    $commit = (Invoke-Checked git @('rev-parse', 'HEAD'))
    Assert-Source $commit
    $versionMatch = [regex]::Match((Get-Content -Raw -LiteralPath 'CMakeLists.txt'), '(?m)^project\(uDAW VERSION (\d+\.\d+\.\d+)\s')
    if (!$versionMatch.Success) { throw 'Could not read the uDAW version in CMakeLists.txt.' }
    $version = $versionMatch.Groups[1].Value
    $versionDirectory = Join-Path $versions "uDAW-$version"

    $null = [IO.Directory]::CreateDirectory($versions)
    foreach ($directory in @($output, $versions, $latest, $versionDirectory)) {
        if (Test-Path -LiteralPath $directory) {
            $item = Get-Item -LiteralPath $directory -Force
            if (!$item.PSIsContainer -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
                throw "Expected a regular directory at '$directory'."
            }
        }
    }
    $lock = [IO.File]::Open((Join-Path $output '.build-latest.lock'), 'OpenOrCreate', 'ReadWrite', 'None')
    try {
        if ((Test-Path -LiteralPath $latest) -and !(Test-Path -LiteralPath (Join-Path $latest $commitFile) -PathType Leaf)) {
            throw 'The existing build/latest has no build record. Move it aside before publishing.'
        }
        if ((Test-Path -LiteralPath $versionDirectory) -and
            ((Get-Content -LiteralPath (Join-Path $versionDirectory $commitFile) -ErrorAction SilentlyContinue) -ne $commit)) {
            throw "uDAW $version already has a saved build. Increment the app version for the new commit."
        }

        if ($PromoteOnly) {
            if (!(Test-Path -LiteralPath $versionDirectory)) {
                throw "No verified uDAW $version package exists to promote."
            }
        }
        else {
            $cache = Join-Path $BuildDirectory 'CMakeCache.txt'
            if (!(Test-Path -LiteralPath $cache -PathType Leaf)) {
                throw "Configure CMake in '$BuildDirectory' before building uDAW."
            }
            if (Select-String -LiteralPath $cache -Pattern '^UDAW_FAST_UI:BOOL=(ON|TRUE|YES|1)$' -Quiet) {
                throw "Use a full build directory for releases. UDAW_FAST_UI is enabled in '$BuildDirectory'."
            }
            $source = [regex]::Match((Get-Content -Raw -LiteralPath $cache), '(?m)^CMAKE_HOME_DIRECTORY:INTERNAL=([^\r\n]+)')
            if (!$source.Success -or (Resolve-Path -LiteralPath $source.Groups[1].Value).Path -ne $root) {
                throw "The build directory '$BuildDirectory' was configured for a different source checkout."
            }
            Invoke-Checked cmake @('--build', $BuildDirectory, '--config', 'Release', '--parallel', "$Parallel", '--target', 'MyDaw', 'uDAWTests', 'uDAWSoundscapeDspTest')
            $testReport = Join-Path (Resolve-Path -LiteralPath $BuildDirectory).Path 'test-results.xml'
            Invoke-Checked ctest @('--test-dir', $BuildDirectory, '-C', 'Release', '--output-on-failure', '--no-tests=error',
                '--output-junit', $testReport)
            Assert-Source $commit
        }
        if (!(Test-Path -LiteralPath $versionDirectory)) {
            Invoke-Checked cmake @('--install', $BuildDirectory, '--config', 'Release', '--component', 'uDAWPortable', '--prefix', $stage)
            if ((Get-Item -LiteralPath (Join-Path $stage 'uDAW.exe')).VersionInfo.ProductVersion -ne $version) {
                throw "The staged executable has the wrong version for uDAW $version."
            }
            Set-Content -LiteralPath (Join-Path $stage $commitFile) -Value $commit -Encoding ascii
            Set-Content -LiteralPath (Join-Path $stage $inventoryFile) -Value (Get-PackageInventory $stage) -Encoding UTF8 -NoNewline
            Rename-BuildDirectory $stage $versionDirectory
        }

        $inventoryPath = Join-Path $versionDirectory $inventoryFile
        if (!(Test-Path -LiteralPath $inventoryPath -PathType Leaf) -or
            ((Get-Item -LiteralPath $inventoryPath -Force).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
            throw "The uDAW $version package has no verified inventory at '$versionDirectory'."
        }
        $inventory = Get-Content -LiteralPath $inventoryPath -Raw -Encoding UTF8
        Assert-Package $versionDirectory $version $inventory
        Copy-Item -LiteralPath $versionDirectory -Destination $candidate -Recurse
        Assert-Package $candidate $version $inventory
        Assert-Source $commit
        if (Test-Path -LiteralPath $latest) {
            try {
                Rename-BuildDirectory $latest $previous
            }
            catch [System.UnauthorizedAccessException], [System.IO.IOException] {
                if (!(Test-Path -LiteralPath $latest) -or (Test-Path -LiteralPath $previous)) { throw }
                Write-Warning "Verified uDAW $version ($commit) is ready at '$versionDirectory'. Windows is holding build/latest open. Close any app using it, then run build-latest.ps1 -PromoteOnly."
                exit 2
            }
        }
        try {
            Rename-BuildDirectory $candidate $latest
        }
        catch {
            if (Test-Path -LiteralPath $previous) { Rename-BuildDirectory $previous $latest }
            throw
        }
        Remove-StagingDirectory $previous
        Write-Output "uDAW $version ($commit) is ready in build/latest."
    }
    finally {
        try {
            Remove-StagingDirectory $stage
            Remove-StagingDirectory $candidate
        }
        finally { $lock.Dispose() }
    }
}
finally { Pop-Location }
