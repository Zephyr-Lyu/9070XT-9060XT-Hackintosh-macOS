#!/usr/bin/perl
# update-manifest.pl <manifest.json> <root prefix ("" = the real system)> <accel version> <accel UUID>
# Brings the desktop service's manifest in line with the files that are installed NOW, the way RDNA4 Install's gen_desktop_manifest
# computes them: aux_sha256, the accelerator kext's identity, the hash of every file under "installed_files", and startup.py's hash
# under "package_files". TEXT edits only: the file is never re-encoded (startup.py relies on the ORDER of "drivers").
# Writes <manifest>.tmp; the caller checks it (check-manifest.pl) and moves it into place.
use strict; use warnings;
my ($m, $root, $aver, $auuid) = @ARGV;
die "usage\n" unless defined $auuid && $auuid =~ /^[0-9A-F]{8}(-[0-9A-F]{4}){3}-[0-9A-F]{12}$/ && $aver =~ /^\d+\.\d+\.\d+$/;
sub sha { my ($p) = @_; my $h = `/usr/bin/shasum -a 256 "$p" 2>/dev/null`; $h =~ /^([0-9a-f]{64})\s/ or die "cannot hash $p\n"; return $1; }
local $/; open my $f, '<', $m or die "$m: $!\n"; my $t = <$f>; close $f;
my $n;
$n = ($t =~ s/("aux_sha256": ")[0-9a-f]{64}(")/$1 . sha("$root\/Library\/Extensions\/Navi48Accel.kext\/Contents\/MacOS\/Navi48Accel") . $2/ge);
die "aux_sha256: $n matches\n" unless $n == 1;
$n = ($t =~ s/("com\.navi48\.accelprobe": \[")[^"]+(", ")[0-9A-Fa-f-]{36}("\])/$1$aver$2$auuid$3/g);
die "accelprobe: $n matches\n" unless $n == 1;
$n = ($t =~ s/("startup\.py": ")[0-9a-f]{64}(")/$1 . sha("$root\/usr\/local\/navi48\/desktop\/startup.py") . $2/ge);
die "startup.py: $n matches\n" unless $n == 1;
my $files = 0;
$t =~ s/^(\s*"(\/[^"]+)": ")([0-9a-f]{64})(",?[ \t]*)$/ $files++; $1 . sha("$root$2") . $4 /gme;
die "installed_files: only $files entries\n" unless $files >= 13;
open my $o, '>', "$m.tmp" or die "$m.tmp: $!\n"; print $o $t; close $o;
print "manifest: aux_sha256, accelprobe $aver, startup.py and $files installed files recomputed\n";
