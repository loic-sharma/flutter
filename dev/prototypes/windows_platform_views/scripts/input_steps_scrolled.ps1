Step 'scroll list 100' { [I]::Wheel(650,350,-120) }
Step 'double click' { [I]::Click(120,77); [void][I]::PostMessage([I]::V,0x201,[IntPtr]1,[IntPtr]((77 -shl 16) -bor 120)); [void][I]::PostMessage([I]::V,0x202,[IntPtr]0,[IntPtr]((77 -shl 16) -bor 120)); [void][I]::PostMessage([I]::V,0x201,[IntPtr]1,[IntPtr]((77 -shl 16) -bor 120)); [void][I]::PostMessage([I]::V,0x202,[IntPtr]0,[IntPtr]((77 -shl 16) -bor 120)); Start-Sleep -Milliseconds 300 }
Step 'drag, release outside page' { [I]::Move(100,130); [void][I]::PostMessage([I]::V,0x201,[IntPtr]1,[IntPtr]((130 -shl 16) -bor 100)); Start-Sleep -Milliseconds 100; [I]::Move(700,600,1); [void][I]::PostMessage([I]::V,0x202,[IntPtr]0,[IntPtr]((600 -shl 16) -bor 700)); Start-Sleep -Milliseconds 300 }
Step 'click page input' { [I]::Click(300,77); [I]::Type('s') }
Step 'dialog while page focused' { [I]::Click(260,30) }
Step 'wheel over dialog' { [I]::Wheel(372,330,-120) }
Step 'close, type in page' { [I]::Click(500,437); [I]::Type('t') }
