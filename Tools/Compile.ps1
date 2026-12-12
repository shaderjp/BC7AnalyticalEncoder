param([string]$Compiler,[string]$Output)
$ErrorActionPreference = 'Stop'
Set-Location "$PSScriptRoot\.."
function Build-Shader($file,$entry,$name,$opt) {
    $target=Join-Path $Output "$name.cso"
    $latest=(Get-Item $file,$PSCommandPath,$Compiler,'Shaders\BC7F\Tables.hlsli' | Sort-Object LastWriteTimeUtc -Descending | Select-Object -First 1).LastWriteTimeUtc
    if ((Test-Path $target) -and (Get-Item $target).LastWriteTimeUtc -gt $latest) {return}
    & $Compiler -T cs_6_6 -E $entry -HV 2021 -O3 -D "OPT=$opt" -Fo $target $file
    if($LASTEXITCODE){throw "DXC failed for $name"}
}
foreach($entry in 'TryMode456CS','TryMode137CS','TryMode02CS','EncodeBlockCS'){
    Build-Shader 'Shaders\DirectXTex\BC7Encode.hlsl' $entry $entry 1
}
Build-Shader 'Shaders\Visualization\Decode.hlsl' Decode Decode 1
Build-Shader 'Shaders\BC7F\Encoder.hlsl' Encode Analytical 1
Build-Shader 'Shaders\BC7F\Encoder.hlsl' Encode Baseline 0
