if ($Extra -match 'UNMERGED') { Step 'start' {}; Step 'text field works' { [I]::Click(100,30); [I]::Type('hi') }; Step 'wheel list' { [I]::Wheel(650,350,-120) }; [I]::Save("$Out-fallback.png"); return }
Add-Type -AssemblyName System.Windows.Forms
$f=[Windows.Forms.Form]::new(); $f.Text='Focus test'; $f.StartPosition='Manual'; $f.Location='850,60'; $f.Size='200,120'; $f.TopMost=$true
function Away { $f.Show(); [I]::Front($f.Handle); 1..8 | % { [Windows.Forms.Application]::DoEvents(); Start-Sleep -Milliseconds 80 }; "fg=$(if([I]::GetForegroundWindow() -eq $h){'demo'}elseif([I]::GetForegroundWindow() -eq $f.Handle){'other'}else{'?'})" }
function Back { [I]::Front($h); 1..8 | % { [Windows.Forms.Application]::DoEvents(); Start-Sleep -Milliseconds 80 }; "fg=$(if([I]::GetForegroundWindow() -eq $h){'demo'}else{'?'})" }
Step 'start' {}
Step 'cursor over button' { [I]::CursorAt(120,160) }
Step 'cursor over page input' { [I]::CursorAt(300,157) }
Step 'cursor over drag box' { [I]::CursorAt(100,230) }
Step 'cursor over Flutter button' { [I]::CursorAt(260,30) }
Step 'cursor over Flutter field' { [I]::CursorAt(100,30) }
Step 'cursor over list' { [I]::CursorAt(650,350) }
Step 'click page input' { [I]::Click(300,157); [I]::Type('a') }
Step 'leave app from page' { Away }
Step 'return to app' { Back }
Step 'type after return' { [I]::Type('b') }
Step 'focus Flutter field' { [I]::Click(100,30) }
Step 'leave app from Flutter' { Away }
Step 'return to app' { Back; [I]::Type('c') }
$f.Close()
Step 'second web view' { [I]::Click(460,30); Start-Sleep 2 }
Step 'focus page 1' { [I]::Click(300,157) }
Step 'focus page 2' { [I]::Click(300,517); [I]::Type('x') }
Step 'focus page 1' { [I]::Click(300,157); [I]::Type('y') }
Step 'fast page-field-page-field' { 1..5 | % { foreach($q in (300,157),(100,30)) { [I]::PostMessage([I]::V,0x201,[IntPtr]1,[IntPtr](($q[1] -shl 16) -bor $q[0])) | Out-Null; [I]::PostMessage([I]::V,0x202,[IntPtr]0,[IntPtr](($q[1] -shl 16) -bor $q[0])) | Out-Null } }; Start-Sleep 1 }
Step 'type in field' { [I]::Type('z') }
Step 'focus page 1, remove it' { [I]::Click(300,157); [I]::Click(560,30) }
Step 'type in field' { [I]::Click(100,30); [I]::Type('w') }
Step 'add it back' { [I]::Click(560,30); Start-Sleep 2; [I]::Click(300,157); [I]::Type('v') }
