-- RDNA4 Settings: runs n48-settings.sh (its own dialogs; writes only the driver's fan keys through macOS's password dialog).
on run
	do shell script "/bin/sh " & quoted form of ((POSIX path of (path to me)) & "Contents/Resources/Installer/n48-settings.sh") & " >/dev/null 2>&1 &"
end run
