-- RDNA4 Vulkan Games: lets Vulkan games draw with RDNA4's own Vulkan driver (RADV) instead of MoltenVK.
-- The work is done by /usr/local/navi48/vulkan/rdna4-vk-game.sh (no administrator rights):
--  * "Switch games": the game's own .app is replaced by an RDNA4 Vulkan build, so Steam's Play button starts it; the original
--    .app goes to ~/Applications/RDNA4 Vulkan/Original apps (backup); game data and saves are never touched
--  * "Separate copy": a copy next to the untouched game (~/Applications/RDNA4 Vulkan)
property tool : "/usr/local/navi48/vulkan/rdna4-vk-game.sh"
property T : "RDNA4 Vulkan Games"
property aSwitch : "Switch Steam's Vulkan games to RDNA4 (Play button)"
property aPick : "Switch one game (choose its .app)"
property aRestore : "Put a game's original back (MoltenVK)"
property aCopy : "Make a separate copy (game left as it is)"
property aRemove : "Remove a separate copy"

on run
	try
		do shell script "test -x " & quoted form of tool
	on error
		display dialog "The RDNA4 Vulkan driver is not installed (" & tool & "). Run RDNA4 Install first." buttons {"OK"} default button 1 with icon stop with title T
		return
	end try
	set state to do shell script quoted form of tool & " list"
	if state is "" then set state to "(nothing switched yet)"
	set what to choose from list {aSwitch, aPick, aRestore, aCopy, aRemove} with title T with prompt "Vulkan games can draw with RDNA4's own Vulkan driver (RADV) instead of MoltenVK. Switching replaces only the game's .app (the original is kept as a backup; data and saves are not touched). After a game update in Steam, switch it again." & return & return & state default items {aSwitch}
	if what is false then return
	set what to item 1 of what
	if what is aSwitch then
		set found to paragraphs of (do shell script quoted form of tool & " scan")
		if (count of found) is 0 then
			display dialog "No Vulkan game was found in the Steam libraries." buttons {"OK"} default button 1 with title T
			return
		end if
		set picked to choose from list found with title T with prompt "Vulkan games in Steam. Choose the ones to switch to RDNA4 (Cmd-click for several):" default items found with multiple selections allowed
		if picked is false then return
		set out to ""
		repeat with g in picked
			set out to out & runTool("replace", g as text) & return
		end repeat
		display dialog out buttons {"OK"} default button 1 with title T
	else if what is aPick then
		set out to runTool("replace", POSIX path of (chooseGame("Choose the game's application (.app):")))
		display dialog out buttons {"OK"} default button 1 with title T
	else if what is aRestore then
		set out to runTool("restore", POSIX path of (chooseGame("Choose the game whose original .app should come back:")))
		display dialog out buttons {"OK"} default button 1 with title T
	else if what is aCopy then
		set out to runTool("make", POSIX path of (chooseGame("Choose the game's application (.app):")))
		set copyPath to ""
		repeat with l in paragraphs of out
			if l starts with "made: " then set copyPath to text 7 thru -1 of l
		end repeat
		if copyPath is "" then
			display dialog out buttons {"OK"} default button 1 with title T
			return
		end if
		set b to button returned of (display dialog out buttons {"Show in Finder", "Open the game", "Done"} default button "Open the game" with title T)
		if b is "Open the game" then do shell script "open " & quoted form of copyPath
		if b is "Show in Finder" then do shell script "open -R " & quoted form of copyPath
	else
		set out to runTool("remove", POSIX path of (chooseGame("Choose the ORIGINAL game whose RDNA4 Vulkan copy should be removed:")))
		display dialog out buttons {"OK"} default button 1 with title T
	end if
end run

on runTool(cmd, p)
	try
		return do shell script quoted form of tool & " " & cmd & " " & quoted form of p & " 2>&1"
	on error msg
		return msg
	end try
end runTool

on chooseGame(prompt)
	set steamDir to (POSIX path of (path to home folder)) & "Library/Application Support/Steam/steamapps/common/"
	try
		set startAt to POSIX file steamDir as alias
	on error
		set startAt to path to applications folder
	end try
	return choose file with prompt prompt of type {"com.apple.application-bundle"} default location startAt
end chooseGame
