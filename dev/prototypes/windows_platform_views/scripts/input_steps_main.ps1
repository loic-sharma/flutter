Step 'start' { [I]::Save("$Out-start.png") }
if ($Extra -match 'UNMERGED') { Step 'text field works' { [I]::Click(100,30); [I]::Type('hi') }; return }
Step 'click button' { [I]::Click(120,160) }
Step 'hover' { [I]::Move(260,230) }
Step 'leave' { [I]::Move(650,30) }
Step 'drag 200px, past box' { [I]::Drag(100,230,200) }
Step 'right click' { [I]::Click(120,320,0x204,2) }
Step 'click page input' { [I]::Click(300,157) }
Step 'type in page' { [I]::Type('web') }
Step 'click Flutter field' { [I]::Click(100,30) }
Step 'type in Flutter' { [I]::Type('app') }
Step 'back to page input' { [I]::Click(300,157) }
Step 'type in page' { [I]::Type('!') }
Step 'wheel over page' { [I]::Wheel(400,350,-120) }
Step 'wheel over list' { [I]::Wheel(650,350,-120) }
Step 'wheel over list back' { [I]::Wheel(650,350,120) }
Step 'open dialog' { [I]::Click(260,30) }
Step 'click dialog over page' { [I]::Click(372,350); [I]::Save("$Out-dialog.png") }
Step 'close dialog' { [I]::Click(500,437) }
Step 'resize' { [I]::Click(360,30); [I]::Save("$Out-large.png") }
Step 'second web view' { [I]::Click(460,30); Start-Sleep 2; [I]::Save("$Out-second.png") }
