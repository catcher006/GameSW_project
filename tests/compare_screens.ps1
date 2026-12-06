param(
    [Parameter(Mandatory)][string]$Baseline,
    [Parameter(Mandatory)][string]$Current,
    [Parameter(Mandatory)][string]$Repeat,
    [Parameter(Mandatory)][string]$Output
)
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Drawing
Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @"
using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;
public static class ScreenPixels {
    static byte[] Read(Bitmap image) {
        var rect = new Rectangle(0,0,image.Width,image.Height);
        var data = image.LockBits(rect,ImageLockMode.ReadOnly,PixelFormat.Format24bppRgb);
        try {
            int stride = image.Width*3;
            var raw = new byte[stride*image.Height];
            for(int y=0;y<image.Height;y++)
                Marshal.Copy(IntPtr.Add(data.Scan0,y*data.Stride),raw,y*stride,stride);
            return raw;
        } finally { image.UnlockBits(data); }
    }
    public static string PixelHash(string path) {
        using(var image=new Bitmap(path))
        using(var hash=System.Security.Cryptography.SHA256.Create())
            return BitConverter.ToString(hash.ComputeHash(Read(image))).Replace("-","").ToLowerInvariant();
    }
    public static int[] Compare(string left,string right,string output) {
        using(var a=new Bitmap(left))
        using(var b=new Bitmap(right))
        using(var diff=new Bitmap(a.Width,a.Height,PixelFormat.Format24bppRgb)) {
            if(a.Size!=b.Size) throw new ArgumentException("Image dimensions changed: "+right);
            int w=a.Width,h=a.Height;
            var first=Read(a); var second=Read(b); var mask=new byte[w*3];
            int[] totals={w,h,0,w,h,-1,-1,0,0,0,0};
            var data=diff.LockBits(new Rectangle(0,0,w,h),ImageLockMode.WriteOnly,PixelFormat.Format24bppRgb);
            try {
                for(int y=0;y<h;y++) {
                    Array.Clear(mask,0,mask.Length);
                    for(int x=0;x<w;x++) {
                        int i=(y*w+x)*3;
                        if(first[i]==second[i] && first[i+1]==second[i+1] && first[i+2]==second[i+2]) continue;
                        mask[x*3]=mask[x*3+2]=255;
                        totals[2]++;totals[3]=Math.Min(totals[3],x);totals[4]=Math.Min(totals[4],y);
                        totals[5]=Math.Max(totals[5],x);totals[6]=Math.Max(totals[6],y);
                        if(w==1280 && h==720) {
                            if(x>=18 && x<242 && y>=18 && y<242) totals[7]++;
                            if(x>=928 && x<1262 && y>=18 && y<198) totals[8]++;
                            if(x>=598 && x<682 && y>=12 && y<96) totals[9]++;
                            if(x>=90 && x<1190 && y>=548 && y<700) totals[10]++;
                        }
                    }
                    Marshal.Copy(mask,0,IntPtr.Add(data.Scan0,y*data.Stride),mask.Length);
                }
            } finally { diff.UnlockBits(data); }
            diff.Save(output,ImageFormat.Png);
            return totals;
        }
    }
}
"@
function Find-Frame([string]$Folder,[string]$Name) {
    foreach($ext in '.bmp','.png') {
        $candidate=Join-Path $Folder ($Name+$ext)
        if(Test-Path -LiteralPath $candidate -PathType Leaf) { return (Resolve-Path -LiteralPath $candidate).Path }
    }
    throw "Missing capture $Name in $Folder"
}
$manifest=Get-Content -Raw -Encoding UTF8 (Join-Path (Split-Path $Baseline) 'screens.json') | ConvertFrom-Json
if(@($manifest).Count -ne 23 -or @($manifest.file | Select-Object -Unique).Count -ne 23) {throw 'Expected 23 distinct reference frames'}
$folder=New-Item -ItemType Directory -Path $Output -ErrorAction Stop
$rows=foreach($ref in $manifest) {
    $name=[IO.Path]::GetFileNameWithoutExtension($ref.file)
    $isHud=$name -in 'bag-hud','spawn-hud'
    $old=(Resolve-Path -LiteralPath (Join-Path $Baseline $ref.file)).Path
    if([ScreenPixels]::PixelHash($old) -ne $ref.decoded.sha256_bgr24) {throw "Baseline pixels changed: $name"}
    $new=Find-Frame $Current $name
    $again=Find-Frame $Repeat $name
    foreach($kind in 'before-after','repeat') {
        $left,$right=if($kind -eq 'repeat') {$new,$again} else {$old,$new}
        $mask="$kind-$name.png"
        $v=[ScreenPixels]::Compare($left,$right,(Join-Path $folder.FullName $mask))
        [pscustomobject]@{scene=$name;pair=$kind;hud=$isHud;width=$v[0];height=$v[1];changed=$v[2];
            bounds=if($v[2]){@($v[3..6])}else{$null};mask=$mask;
            hud_regions=if($isHud){@{status=$v[7];equipment=$v[8];logo=$v[9];dialogue_common=$v[10]}}else{$null}}
    }
}
$rows | ConvertTo-Json -Depth 5 | Set-Content -Encoding UTF8 -LiteralPath (Join-Path $folder.FullName 'pixels.json')
if(@($rows | Where-Object {-not $_.hud -and $_.changed}).Count) {exit 1}
