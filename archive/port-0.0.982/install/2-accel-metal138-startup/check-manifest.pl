#!/usr/bin/perl
# check-manifest.pl <manifest.json> <root prefix> : the same file checks startup.py's verify_install makes, against the files under
# <root prefix>. Exit 0 = every hash matches and the manifest's shape is what the service expects.
use strict; use warnings; use JSON::PP;
my ($m, $root) = @ARGV; $root //= '';
sub sha { my ($p) = @_; my $h = `/usr/bin/shasum -a 256 "$p" 2>/dev/null`; return $h =~ /^([0-9a-f]{64})\s/ ? $1 : "unreadable"; }
local $/; open my $f, '<', $m or die "$m: $!\n"; my $t = <$f>; close $f;
my $j = JSON::PP->new->decode($t);
my @bad;
for my $k (qw(version native_only os_build aux_kext aux_sha256 drivers helpers package_files installed_files)) { push @bad, "missing key $k" unless exists $j->{$k}; }
# the ORDER of "drivers" in the text (startup.py: list(EXPECTED)[:2] must be the kernel driver and RDNA4FB)
my @order = ($t =~ /"(com\.[A-Za-z0-9.]+)": \["/g);
push @bad, "drivers order is @order" unless "@order" eq "com.navi48.bringup com.hackintosh.RDNA4FB com.navi48.accelprobe";
push @bad, "aux_sha256 does not match the accel binary" unless $j->{aux_sha256} eq sha("$root$j->{aux_kext}/Contents/MacOS/Navi48Accel");
my $base = "$root/usr/local/navi48/desktop";
for my $h (sort keys %{$j->{helpers}}) { push @bad, "helper $h" unless $j->{helpers}{$h} eq sha("$base/$h"); }
for my $p (sort keys %{$j->{package_files}}) {
  my $path = $p =~ /\.plist$/ ? "$root/Library/LaunchDaemons/$p" : "$base/$p";
  push @bad, "package file $p" unless $j->{package_files}{$p} eq sha($path);
}
for my $p (sort keys %{$j->{installed_files}}) { push @bad, "installed file $p" unless $j->{installed_files}{$p} eq sha("$root$p"); }
if (@bad) { print "MANIFEST CHECK FAILED:\n", map { "  $_\n" } @bad; exit 1; }
printf "manifest check ok: %d helpers, %d package files, %d installed files; drivers %s\n", scalar(keys %{$j->{helpers}}), scalar(keys %{$j->{package_files}}),
  scalar(keys %{$j->{installed_files}}), join(", ", map { "$_ $j->{drivers}{$_}[0]" } @order);
