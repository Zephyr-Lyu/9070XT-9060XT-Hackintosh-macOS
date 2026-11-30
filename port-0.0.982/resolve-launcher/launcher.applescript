-- DaVinci Resolve with the RDNA4 GPU-detection helper (libn48resolve.dylib, loaded into Resolve only).
-- Source and notes: ~/rdna4-build/resolve-gpu/n48resolve.c
set helper to (POSIX path of (path to home folder)) & "Library/Application Support/RDNA4-Resolve/libn48resolve.dylib"
set resolveBin to "/Applications/DaVinci Resolve/DaVinci Resolve.app/Contents/MacOS/Resolve"
try
	do shell script "/bin/test -f " & quoted form of helper & " && /bin/test -x " & quoted form of resolveBin
on error
	display dialog "DaVinci Resolve veya RDNA4 yardımcı kütüphanesi bulunamadı." buttons {"Tamam"} default button 1 with icon stop
	return
end try
try
	do shell script "/usr/bin/pgrep -x Resolve"
	do shell script "/usr/bin/open " & quoted form of "/Applications/DaVinci Resolve/DaVinci Resolve.app"
	return
end try
do shell script "DYLD_INSERT_LIBRARIES=" & quoted form of helper & " " & quoted form of resolveBin & " > /dev/null 2>&1 &"
