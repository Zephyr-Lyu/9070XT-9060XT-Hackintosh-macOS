-- RDNA4 Report: one click, a privacy-safe report file on the Desktop for a bug report (n48-report.sh).
on run
	try
		set f to do shell script "/bin/sh " & quoted form of ((POSIX path of (path to me)) & "Contents/Resources/Installer/n48-report.sh")
	on error errText
		display dialog "The report could not be created: " & errText with title "RDNA4 Report" buttons {"Close"} default button 1
		return
	end try
	display dialog "The report is ready:" & return & f & return & return & "It contains no serial numbers or user names. It also contains the WindowServer crash reports and the RDNA4 service logs of this start. Attach this file to your bug report." with title "RDNA4 Report" buttons {"Show"} default button 1
	do shell script "open -R " & quoted form of f
end run
