@echo -off
# RDNA4 recovery (UEFI Shell script, run by the OpenCore boot-picker entry "RDNA4: Remove the driver").
# Restores the OpenCore config.plist of before the RDNA4 install on the ONE volume that carries our marker, then restarts.
# OpenCore then boots without the driver; the rest is removed from macOS with "RDNA4 Uninstall".
echo "RDNA4: putting the OpenCore settings back as they were before the install..."
for %a run (0 15)
  if exist fs%a:\EFI\OC\rdna4-restore.txt then
    if exist fs%a:\EFI\OC\config.plist.rdna4-pre then
      cp -q fs%a:\EFI\OC\config.plist.rdna4-pre fs%a:\EFI\OC\config.plist
      rm -q fs%a:\EFI\OC\rdna4-restore.txt
      echo "RDNA4: done. Restarting; once macOS is up, remove the remaining files with RDNA4 Uninstall."
      stall 3000000
      reset
    endif
  endif
endfor
echo "RDNA4: no install backup found, nothing was changed."
stall 5000000
reset
