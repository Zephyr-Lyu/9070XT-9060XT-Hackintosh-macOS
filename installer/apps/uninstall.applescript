-- RDNA4 Uninstall: undoes everything the installer's receipt lists (config.plist back from its backup, files removed, NVRAM keys deleted).
on run
	set res to (POSIX path of (path to me)) & "Contents/Resources/Installer/"
	set b to button returned of (display dialog "The RDNA4 driver will be removed and your OpenCore settings put back as they were before the install." with title "RDNA4 Uninstall" buttons {"Cancel", "Uninstall"} default button "Cancel" with icon caution)
	if b is not "Uninstall" then return
	try
		do shell script "/bin/sh " & quoted form of (res & "n48-install-root.sh") & " uninstall 2>&1" with administrator privileges with prompt "RDNA4 Uninstall wants to remove the driver."
	on error errText
		display dialog "The removal did not finish:" & return & return & errText with title "RDNA4 Uninstall" buttons {"Close"} default button 1 with icon stop
		return
	end try
	set r to button returned of (display dialog "The driver was removed. Restart to finish." with title "RDNA4 Uninstall" buttons {"Later", "Restart"} default button "Restart")
	if r is "Restart" then tell application "System Events" to restart
end run
