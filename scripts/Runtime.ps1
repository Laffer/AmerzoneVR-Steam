function Get-VerifiedDownload {
    param([string]$Uri,[string]$Destination,[string]$Sha256)
    if ((Test-Path -LiteralPath $Destination -PathType Leaf) -and
        (Get-FileHash -LiteralPath $Destination -Algorithm SHA256).Hash -eq $Sha256) { return }
    [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
    Invoke-WebRequest -UseBasicParsing -Uri $Uri -OutFile $Destination
    if ((Get-FileHash -LiteralPath $Destination -Algorithm SHA256).Hash -ne $Sha256) {
        throw "The downloaded helper failed verification: $(Split-Path -Leaf $Destination)"
    }
}

function Initialize-WalkingRuntime {
    param([string]$ModRoot,[switch]$BootstrapOnly)
    $runtimeRoot = Join-Path $ModRoot '.runtime'
    $pythonRoot = Join-Path $runtimeRoot 'python-3.13.17'
    $python = Join-Path $pythonRoot 'python.exe'
    $pythonZip = Join-Path $runtimeRoot 'python-3.13.17-embed-amd64.zip'
    $pipName = 'pip-26.2.2-py3-none-any.whl'
    $pipWheel = Join-Path $runtimeRoot $pipName
    $dependencies = Join-Path $runtimeRoot 'deps'
    New-Item -ItemType Directory -Path $runtimeRoot,$pythonRoot,$dependencies -Force | Out-Null
    if (!(Test-Path -LiteralPath $python -PathType Leaf)) {
        Write-Host 'Downloading the walking-data helper runtime...'
        Get-VerifiedDownload -Uri 'https://www.python.org/ftp/python/3.13.17/python-3.13.17-embed-amd64.zip' -Destination $pythonZip -Sha256 '9e35319bffedab8b36ad44d8f377cb4f1733bcec257a0b6d04d94f01486ddb38'
        Expand-Archive -LiteralPath $pythonZip -DestinationPath $pythonRoot -Force
    }
    Get-VerifiedDownload -Uri 'https://files.pythonhosted.org/packages/3f/06/3e4420302363fbb71be3c7f35ce042f54bfca330e3e66b3a2e3c4cca579f/pip-26.2.2-py3-none-any.whl' -Destination $pipWheel -Sha256 'fd7f4dfa8190e014013b9f08f3e973f4e4c26ffd179a204895533a7254813a70'
    @('python313.zip','.','../deps',"../$pipName",'../../scripts','import site') | Set-Content -LiteralPath (Join-Path $pythonRoot 'python313._pth') -Encoding ASCII
    $probe = & $python -B -c "import sys,struct; print('%d.%d.%d/%d' % (*sys.version_info[:3],struct.calcsize('P')*8))"
    if ($LASTEXITCODE -ne 0 -or $probe -ne '3.13.17/64') { throw 'The local helper runtime did not start correctly.' }
    if (!$BootstrapOnly) {
        $requirements = Join-Path $ModRoot 'scripts/requirements.lock'
        $marker = Join-Path $runtimeRoot 'requirements.sha256'
        $digest = (Get-FileHash -LiteralPath $requirements -Algorithm SHA256).Hash
        if (!(Test-Path -LiteralPath $marker) -or (Get-Content -LiteralPath $marker -Raw).Trim() -ne $digest) {
            Write-Host 'Downloading walking-data helper components...'
            $arguments = @('-B','-m','pip','--isolated','--disable-pip-version-check','install','--only-binary=:all:','--no-deps','--require-hashes','--upgrade','--no-warn-script-location','--target',$dependencies,'-r',$requirements)
            Push-Location -LiteralPath $ModRoot
            try {
                $output = & $python @arguments 2>&1
                if ($LASTEXITCODE -ne 0) { throw "Could not install the verified helper components.`n$($output -join [Environment]::NewLine)" }
            } finally { Pop-Location }
            $digest | Set-Content -LiteralPath $marker -Encoding ASCII
        }
    }
    return $python
}
