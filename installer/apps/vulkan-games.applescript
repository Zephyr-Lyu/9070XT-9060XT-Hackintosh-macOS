-- RDNA4 Vulkan Games: makes (or removes) a copy of a Vulkan game that draws with RDNA4's own Vulkan driver (RADV) instead of MoltenVK.
-- The work is done by /usr/local/navi48/vulkan/rdna4-vk-game.sh (no administrator rights: the copies go to ~/Applications/RDNA4 Vulkan).
property tool : "/usr/local/navi48/vulkan/rdna4-vk-game.sh"

on run
	try
		do shell script "test -x " & quoted form of tool
	on error
		display dialog "The RDNA4 Vulkan driver is not installed (" & tool & "). Run RDNA4 Install first." buttons {"OK"} default button 1 with icon stop with title "RDNA4 Vulkan Games"
		return
	end try
	set made to do shell script quoted form of tool & " list"
	if made is "" then set made to "(none yet)"
	set choice to button returned of (display dialog "Make a copy of a Vulkan game that draws with RDNA4's own Vulkan driver (RADV) instead of MoltenVK. The game itself is not changed; the copy goes to ~/Applications/RDNA4 Vulkan and takes no extra disk space. A Steam game needs Steam running; after a game update, make the copy again." & return & return & "Copies:" & return & made buttons {"Remove a copy", "Make a copy", "Cancel"} default button "Make a copy" cancel button "Cancel" with title "RDNA4 Vulkan Games")
	set steamDir to (POSIX path of (path to home folder)) & "Library/Application Support/Steam/steamapps/common/"
	try
		set startAt to POSIX file steamDir as alias
	on error
		set startAt to path to applications folder
	end try
	if choice is "Make a copy" then
		set game to choose file with prompt "Choose the game's application (.app):" of type {"com.apple.application-bundle"} default location startAt
		set p to POSIX path of game
		try
			set out to do shell script quoted form of tool & " make " & quoted form of p & " 2>&1"
		on error msg
			display dialog msg buttons {"OK"} default button 1 with icon stop with title "RDNA4 Vulkan Games"
			return
		end try
		set copyPath to ""
		repeat with l in paragraphs of out
			if l starts with "made: " then set copyPath to text 7 thru -1 of l
		end repeat
		set b to button returned of (display dialog out buttons {"Show in Finder", "Open the game", "Done"} default button "Open the game" with title "RDNA4 Vulkan Games")
		if b is "Open the game" then do shell script "open " & quoted form of copyPath
		if b is "Show in Finder" then do shell script "open -R " & quoted form of copyPath
	else
		set game to choose file with prompt "Choose the ORIGINAL game whose RDNA4 Vulkan copy should be removed:" of type {"com.apple.application-bundle"} default location startAt
		try
			set out to do shell script quoted form of tool & " remove " & quoted form of (POSIX path of game) & " 2>&1"
		on error msg
			set out to msg
		end try
		display dialog out buttons {"OK"} default button 1 with title "RDNA4 Vulkan Games"
	end if
end run
