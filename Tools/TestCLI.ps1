param([ValidateSet('Debug','Release')]$Configuration='Release')
$ErrorActionPreference='Stop'
Set-Location "$PSScriptRoot\.."
$cli = "CLI\bin\$Configuration\BC7EncodeCLI.exe"
$viewer = "bin\$Configuration\BC7AnalyticalEncoder.exe"
$dir = (New-Item -Type Directory -Force "obj\$Configuration\cli-test").FullName
# Odd dimensions and alpha expose row-pitch, edge padding, and rotation mistakes.
Add-Type -AssemblyName System.Drawing
$image = [Drawing.Bitmap]::new(67,39)
for ($y=0;$y -lt 39;$y++){
    for ($x=0;$x -lt 67;$x++){
        $image.SetPixel($x,$y,[Drawing.Color]::FromArgb((($x+$y)*7%256),($x*3),($y*6),($x*$y%256)))
    }
}
$file = Join-Path $dir 'odd image.png'
$image.Save($file,[Drawing.Imaging.ImageFormat]::Png)
$image.Dispose()
& $cli --input $file -o $dir --encoder all --overwrite --verify
if($LASTEXITCODE){throw "CLI --verify failed"}
$keys='bc7f','partial','quick','default','full','baseline','d3d11','d3d11-quick','d3d11-default'
foreach($key in $keys){
    $dds=Get-Item "$dir\odd image.$key.dds"
    if($dds.Length -ne (148+17*10*16)){throw "Bad DDS size for $key"}
}
& $viewer --benchmark --input $file --iterations 1 --export --output $dir
if($LASTEXITCODE){throw 'Reference export failed'}
foreach($key in $keys[0..5]){
    if((Get-FileHash "$dir\input-67-$key.dds").Hash -ne (Get-FileHash "$dir\odd image.$key.dds").Hash){
        throw "Benchmark and CLI differ for $key"
    }
}
& $cli $file -o "$dir\odd image.bc7f.dds" 2>$null | Out-Null
if($LASTEXITCODE -ne 2){throw "Existing DDS was not protected"}
& $cli $file -e invalid 2>$null | Out-Null
if($LASTEXITCODE -ne 2){throw "Invalid encoder accepted"}
& $cli $file --overwrite
if($LASTEXITCODE){throw "Default output failed"}
"CLI passed ($Configuration)"
