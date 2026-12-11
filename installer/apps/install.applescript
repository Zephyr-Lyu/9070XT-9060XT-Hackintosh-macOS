-- RDNA4 Install: the one-click installer. Everything privileged runs in n48-install-root.sh through macOS's own password dialog
-- (asked once: the authorization is reused for the later calls in this same run).
-- The EFI search (find-efi) mounts EFI partitions to look into them. A mounted EFI has no file owners: every program can change
-- what the Mac starts from. Install and update unmount them when they end; every other way out of this run (Cancel in a dialog,
-- an error, "nothing to update") ends in releaseEfi below.
property efiSearched : false
on run
	set efiSearched to false
	try
		my mainFlow()
	on error errText number errNum
		my releaseEfi()
		if errNum is not -128 then error errText number errNum
		return
	end try
	my releaseEfi()
end run
on releaseEfi()
	if not efiSearched then return
	set efiSearched to false
	try
		set q to quoted form of ((POSIX path of (path to me)) & "Contents/Resources/Installer/")
		do shell script "/bin/sh " & q & "n48-install-root.sh release-efi" with prompt "RDNA4 Install wants to unmount the EFI partition it mounted." with administrator privileges
	end try
end releaseEfi
on mainFlow()
	set res to (POSIX path of (path to me)) & "Contents/Resources/Installer/"
	set q to quoted form of res
	-- 1. preflight (no password)
	set pre to do shell script "/bin/sh " & q & "n48-preflight.sh 2>&1; echo \"rc=$?\""
	if pre contains "rc=1" then
		display dialog "This Mac is not ready yet:" & return & return & pre with title "RDNA4 Install" buttons {"Close"} default button 1 with icon stop
		return
	end if
	-- rc7f: the driver is already installed (by this installer): update it in place (one run, one restart) instead of Uninstall + Install
	set inst to do shell script "/bin/sh " & q & "n48-install-root.sh installed 2>/dev/null || echo not-installed"
	if inst starts with "installed" then
		set msg to "The RDNA4 driver is already installed on this Mac (Metal " & (text 11 thru -1 of inst) & ")." & return & return & ¬
			"Update it to this release?" & return & return & ¬
			"• Only the files that differ are replaced; a copy of each is kept first." & return & ¬
			"• Your OpenCore backup, RDNA4 Settings choices and application lists stay." & return & ¬
			"• One restart afterwards. \"RDNA4 Uninstall\" still undoes everything." & return & return & ¬
			"macOS will ask for your password once, in its own window."
		set b to button returned of (display dialog msg with title "RDNA4 Install" buttons {"Cancel", "Update"} default button "Update" with icon note)
		if b is not "Update" then return
		-- the EFI, as for an install (asks only if there are several); the one whose driver kext is running now comes first and is preselected
		try
			set found to do shell script "/bin/sh " & q & "n48-install-root.sh find-efi" with prompt "RDNA4 Install wants to update the driver." with administrator privileges
			set efiSearched to true
			set drv to do shell script "/bin/sh " & q & "n48-install-root.sh driver-efi" with administrator privileges
		on error
			return
		end try
		set efis to paragraphs of found
		if (count of efis) is 0 or found is "" then
			display dialog "No EFI partition with OpenCore was found." with title "RDNA4 Install" buttons {"Close"} default button 1 with icon stop
			return
		end if
		set drvLine to ""
		if drv is not "" then set drvLine to paragraph 1 of drv
		set ordered to {}
		if drvLine is not "" and efis contains drvLine then set end of ordered to drvLine
		repeat with e in efis
			set e to contents of e
			if e is not drvLine and e is not "" then set end of ordered to e
		end repeat
		if (count of ordered) is 1 then
			set efi to item 1 of ordered
		else
			set pick to choose from list ordered with title "RDNA4 Install" with prompt "Choose the EFI you start from. The first one holds the driver that is running now:" default items {item 1 of ordered} OK button name "Continue"
			if pick is false then return
			set efi to item 1 of pick
		end if
		set AppleScript's text item delimiters to tab
		set mountPoint to text item 2 of efi
		set AppleScript's text item delimiters to ""
		try
			set plan to do shell script "/bin/sh " & q & "n48-install-root.sh update-plan " & quoted form of mountPoint & " " & q & " 2>&1" with administrator privileges
		on error errText
			display dialog "The driver cannot be updated; nothing was changed:" & return & return & errText with title "RDNA4 Install" buttons {"Close"} default button 1 with icon stop
			return
		end try
		if plan contains "Nothing to update" then
			display dialog plan with title "RDNA4 Install" buttons {"Close"} default button 1 with icon note
			return
		end if
		set b to button returned of (display dialog plan with title "RDNA4 Install" buttons {"Cancel", "Update"} default button "Update")
		if b is not "Update" then return
		try
			set out to do shell script "/bin/sh " & q & "n48-install-root.sh update " & quoted form of mountPoint & " " & q & " 2>&1" with administrator privileges
			set efiSearched to false -- the update unmounted them itself
		on error errText
			set efiSearched to false -- a stopped update unmounts them too
			display dialog "The update stopped:" & return & return & errText & return & return & "The file named in the message was put back; parts replaced before it are listed above it. Run RDNA4 Install again, or RDNA4 Uninstall." with title "RDNA4 Install" buttons {"Close"} default button 1 with icon stop
			return
		end try
		if out contains "Allow it" then
			display dialog "Update complete." & return & return & "One step for you: in the Privacy & Security settings that open now, click \"Allow\" if macOS asks for it. Then restart." with title "RDNA4 Install" buttons {"Open Settings"} default button 1 with icon note
			do shell script "open 'x-apple.systempreferences:com.apple.settings.PrivacySecurity.extension'"
		end if
		set r to button returned of (display dialog "Update complete. Restart the Mac to start the new driver." with title "RDNA4 Install" buttons {"Later", "Restart"} default button "Restart")
		if r is "Restart" then tell application "System Events" to restart
		return
	end if
	-- 2. one screen of explanation
	set msg to "The driver for the RX 9070 / 9070 XT / 9060 XT will be installed." & return & return & ¬
		"• Your OpenCore settings (config.plist) are backed up first." & return & ¬
		"• A signing key just for this Mac is created; it never leaves this Mac." & return & ¬
		"• \"RDNA4 Uninstall\" undoes everything with one click." & return & return & ¬
		"macOS will ask for your password once, in its own window."
	set b to button returned of (display dialog msg with title "RDNA4 Install" buttons {"Cancel", "Continue"} default button "Continue" with icon note)
	if b is not "Continue" then return
	-- 3. find the OpenCore EFI (asks only if there are several)
	try
		set found to do shell script "/bin/sh " & q & "n48-install-root.sh find-efi" with administrator privileges with prompt "RDNA4 Install wants to install the driver."
		set efiSearched to true
	on error
		return
	end try
	set efis to paragraphs of found
	if (count of efis) is 0 or found is "" then
		display dialog "No EFI partition with OpenCore was found." with title "RDNA4 Install" buttons {"Close"} default button 1 with icon stop
		return
	end if
	if (count of efis) is 1 then
		set efi to item 1 of efis
	else
		set pick to choose from list efis with title "RDNA4 Install" with prompt "More than one OpenCore EFI was found. Choose the one you boot from:"
		if pick is false then return
		set efi to item 1 of pick
	end if
	set AppleScript's text item delimiters to tab
	set mountPoint to text item 2 of efi
	set AppleScript's text item delimiters to ""
	-- 4. show every change before making it (same authorization; changes nothing)
	try
		set plan to do shell script "/bin/sh " & q & "n48-install-root.sh plan " & quoted form of mountPoint & " " & q & " 2>&1" with administrator privileges
	on error errText
		display dialog "The driver cannot be installed; nothing was changed:" & return & return & errText with title "RDNA4 Install" buttons {"Close"} default button 1 with icon stop
		return
	end try
	set b to button returned of (display dialog "Changes that will be made:" & return & return & plan with title "RDNA4 Install" buttons {"Cancel", "Install"} default button "Install")
	if b is not "Install" then return
	-- 5. install (same authorization)
	try
		set out to do shell script "/bin/sh " & q & "n48-install-root.sh install " & quoted form of mountPoint & " " & q & " 2>&1" with administrator privileges
		set efiSearched to false -- the install unmounted them itself
	on error errText
		set efiSearched to false -- a stopped install unmounts them too
		display dialog "The installation did not finish. What was put back and what to do next is in the last lines:" & return & return & errText with title "RDNA4 Install" buttons {"Close"} default button 1 with icon stop
		return
	end try
	-- 6. the one step macOS keeps for the user: allow the framebuffer kext, then restart
	display dialog "Installation complete." & return & return & "One last step: in the Privacy & Security settings that open now, click \"Allow\" (macOS asks for this only once). Then restart." with title "RDNA4 Install" buttons {"Open Settings"} default button 1 with icon note
	do shell script "open 'x-apple.systempreferences:com.apple.settings.PrivacySecurity.extension'"
	set r to button returned of (display dialog "Restart the Mac after you have clicked Allow." & return & return & "Normal at the first start: parts of the screen (the login screen, the window of an app you open for the first time) can look PINK for a few seconds. The driver prepares each of macOS's drawing programs once; the pink goes away by itself and should not come back. If it stays longer than a minute, run RDNA4 Report and send the zip." with title "RDNA4 Install" buttons {"Later", "Restart"} default button "Restart")
	if r is "Restart" then tell application "System Events" to restart
end mainFlow
