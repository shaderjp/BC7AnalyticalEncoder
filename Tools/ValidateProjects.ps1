$ErrorActionPreference='Stop'
Set-Location "$PSScriptRoot\.."
$ids=@{}
foreach($file in (Get-Item BC7AnalyticalEncoder.vcxproj,CLI/BC7EncodeCLI.vcxproj)){
[xml]$proj=Get-Content -Raw $file.FullName
[xml]$filters=Get-Content -Raw ($file.FullName+'.filters')
$groups=@{}
foreach($g in $filters.SelectNodes("//*[local-name()='Filter' and @Include]")){
    $id=[guid]::Parse($g.UniqueIdentifier)
    if($groups.ContainsKey($g.Include) -or $ids.ContainsKey($id)){throw "Duplicate filter $($g.Include)"}
    $groups[$g.Include]=$true
    $ids[$id]=$true
}
foreach($key in $groups.Keys){
    if($key.Contains('\') -and !$groups.ContainsKey((Split-Path $key -Parent))){throw "Missing parent of $key"}
}
$all=@{}
foreach($node in $proj.SelectNodes("//*[local-name()='ItemGroup']/*[@Include and local-name()!='ProjectConfiguration']")){
    $path=$node.Include
    if($all.ContainsKey($path) -or !(Test-Path -LiteralPath (Join-Path $file.DirectoryName $path))){throw "Duplicate or missing $path"}
    $all[$path]=$node.LocalName
}
$expected=$all.Count
foreach($node in $filters.SelectNodes("//*[local-name()='ItemGroup']/*[@Include and local-name()!='Filter']")){
    $path=$node.Include
    if($all[$path] -ne $node.LocalName -or @($node.Filter).Count -ne 1 -or !$groups.ContainsKey($node.Filter)){throw "Invalid mapping $path"}
    $all.Remove($path)
}
if($all.Count){throw "Missing items $($all.Keys)"}
"$($file.Name) validated $expected items and $($groups.Count) filters."
}
