param([string]$Data="$PSScriptRoot\..\Results\RTX4070",[int]$Width=1024)
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Drawing
[Threading.Thread]::CurrentThread.CurrentCulture=[Globalization.CultureInfo]::InvariantCulture
$Data=(Resolve-Path $Data).Path
$rows=Import-Csv "$Data\gpu.csv"
$colors=@{bc7f='007767';partial='2268BE';quick='A64C0B';default='96375A';full='663EA6'}
$keys='bc7f','partial','quick','default','full'
$photo=@($rows | Where-Object {$_.suite -eq 'photo' -and $_.width -eq $Width -and $_.method -in $keys})
if($photo.Count -ne 5){throw 'Pass a benchmark directory containing the five GPU methods.'}
function Get-Ink($hex){[Drawing.ColorTranslator]::FromHtml("#$hex")}
function Add-Text($x,$y,$message,$size=23,$color='193248'){
    $font=[Drawing.Font]::new('Segoe UI',[float]$size,[Drawing.FontStyle]::Regular,[Drawing.GraphicsUnit]::Pixel)
    $brush=[Drawing.SolidBrush]::new((Get-Ink $color))
    $g.DrawString([string]$message,$font,$brush,[float]$x,[float]$y)
    $brush.Dispose();$font.Dispose()
}
function Add-Bar($x,$y,$w,$h,$c){
    $brush=[Drawing.SolidBrush]::new((Get-Ink $c))
    $g.FillRectangle($brush,[float]$x,[float]$y,[float]$w,[float]$h)
    $brush.Dispose()
}
function Start-Chart($title,$subtitle){
    $script:b=[Drawing.Bitmap]::new(1480,820)
    $script:g=[Drawing.Graphics]::FromImage($b)
    $g.SmoothingMode='AntiAlias'
    $g.TextRenderingHint='AntiAliasGridFit'
    $g.Clear((Get-Ink 'F6F9FB'))
    Add-Bar 54 48 8 48 '007767'
    Add-Text 82 41 $title 39
    Add-Text 82 104 $subtitle 24 '536879'
}
function End-Chart($name){
    $b.Save("$Data\$name.png",[Drawing.Imaging.ImageFormat]::Png)
    $g.Dispose();$b.Dispose()
}
function Add-Key {
    $x=160
    foreach($key in $keys){
        Add-Bar $x 743 22 22 $colors[$key]
        Add-Text ($x+32) 734 $key 27
        $x+=250
    }
}
Start-Chart 'GPU time vs. RGB quality' "Photo  /  $Width x $Width   |   GPU median in ms (log scale)    |    RGB PSNR in dB"
$lo=[math]::Floor([math]::Log10(($photo | ForEach-Object {[double]$_.median_ms} | Measure-Object -Minimum).Minimum))
$hi=[math]::Ceiling([math]::Log10(($photo | ForEach-Object {[double]$_.median_ms} | Measure-Object -Maximum).Maximum))
$minY=[math]::Floor(($photo | ForEach-Object {[double]$_.RGB_dB} | Measure-Object -Minimum).Minimum)-1
$maxY=[math]::Ceiling(($photo | ForEach-Object {[double]$_.RGB_dB} | Measure-Object -Maximum).Maximum)+1
function Get-X($t){145+1160*([math]::Log10($t)-$lo)/($hi-$lo)}
for($i=$lo;$i -le $hi;$i++){
    $v=[math]::Pow(10,$i);$x=Get-X $v
    Add-Bar $x 191 2 455 'D6E1E6';Add-Text ($x-12) 654 $v
}
for($i=$minY;$i -le $maxY;$i++){
    $y=646-455*($i-$minY)/($maxY-$minY)
    Add-Bar 145 $y 1160 2 'D6E1E6';Add-Text 81 ($y-16) $i
}
foreach($row in $photo){
    $x=Get-X ([double]$row.median_ms)
    $y=646-455*([double]$row.RGB_dB-$minY)/($maxY-$minY)
    $color=$colors[$row.method]
    $brush=[Drawing.SolidBrush]::new((Get-Ink $color))
    $g.FillEllipse($brush,[float]($x-11),[float]($y-11),22,22);$brush.Dispose()
    $dy=if($row.method -in 'partial','full'){-52}else{14}
    Add-Text ($x-25) ($y+$dy) $row.method 25 $color
}
Add-Key
End-Chart 'quality'
Start-Chart 'BC7 mode distribution' "Photo  /  $Width x $Width   |   Share of 4 x 4 blocks"
$pal='E98943','27AA99','AC98EB','F3789B','70B4FF','C6BE4E','375A92','CE4343'
for($j=0;$j -lt 5;$j++){
    $key=$keys[$j];$row=$photo | Where-Object method -EQ $key
    $y=204+94*$j
    Add-Text 70 ($y+6) $key 30 $colors[$key]
    $x=245
    for($m=0;$m -lt 8;$m++){
        $w=1140*$row."m$m"/[math]::Pow([math]::Ceiling($Width/4),2)
        Add-Bar $x $y $w 54 $pal[$m]
        if($w -gt 107){Add-Text ($x+10) ($y+9) ('{0:F1}%' -f ($w/11.4)) 23 $(if($m -eq 6){'FFFFFF'}else{'10232E'})}
        $x+=$w
    }
}
for($m=0;$m -lt 8;$m++){
    Add-Bar (133+$m*158) 725 25 25 $pal[$m]
    Add-Text (166+$m*158) 719 "M$m" 25
}
End-Chart 'modes'
$series=$rows | Where-Object {$_.suite -eq 'photo' -and $_.method -in $keys}
$sizes=@($series | ForEach-Object {[int]$_.width} | Sort-Object -Unique)
if($sizes.Count -lt 2){return}
Start-Chart 'GPU time by resolution' 'Photo  /  square image size in pixels   |   GPU median in ms (log scale)'
$lo=[math]::Floor([math]::Log10(($series | ForEach-Object {[double]$_.median_ms} | Measure-Object -Minimum).Minimum))
$hi=[math]::Ceiling([math]::Log10(($series | ForEach-Object {[double]$_.median_ms} | Measure-Object -Maximum).Maximum))
for($i=$lo;$i -le $hi;$i++){
    $y=642-453*($i-$lo)/($hi-$lo)
    Add-Bar 145 $y 1215 2 'D6E1E6'
    Add-Text 58 ($y-14) ([math]::Pow(10,$i))
}
foreach($key in $keys){
    $pen=[Drawing.Pen]::new((Get-Ink $colors[$key]),5)
    for($j=0;$j -lt $sizes.Count;$j++){
        $row=$series | Where-Object {$_.width -eq $sizes[$j] -and $_.method -eq $key}
        $x=180+1130*$j/($sizes.Count-1)
        $y=642-453*([math]::Log10([double]$row.median_ms)-$lo)/($hi-$lo)
        if($j){$g.DrawLine($pen,[float]$prevX,[float]$prevY,[float]$x,[float]$y)}
        Add-Bar ($x-9) ($y-9) 18 18 $colors[$key]
        if($key -eq 'bc7f'){Add-Text ($x-30) 659 $sizes[$j]}
        $prevX=$x;$prevY=$y
    }
    $pen.Dispose()
}
Add-Key
End-Chart 'resolution'
