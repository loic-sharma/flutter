param([string]$F)
Add-Type -AssemblyName System.Drawing.Common; $b=[Drawing.Bitmap]::new($F)
0..5 | % { $r=$_; $bad=0; $ink=0; for($y=0;$y -lt 110;$y++){ for($x=0;$x -lt 300;$x++){ $p=$b.GetPixel(8+$x,31+$r*110+$y); $q=$b.GetPixel(308+$x,31+$r*110+$y); if($q.G -lt 250){$ink++}; if([Math]::Abs($p.G-$q.G) -gt 24 -or [Math]::Abs($p.R-$q.R) -gt 24){$bad++} } }; "row ${r}: drawn $ink px, differ $bad px" }
