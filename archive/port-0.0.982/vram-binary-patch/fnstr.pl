# usage: perl fnstr.pl <asm> : per function, the sorted set of string literals it references -> "<function>\t<lit1>|<lit2>|..."
my ($asm) = @ARGV; my ($fn, %s);
open my $f, '<', $asm or die;
while (<$f>) { if (/^(_[_A-Za-z0-9.\$]+):$/) { $fn = $1; next } if (/literal pool for: "(.*)/) { my $l = substr($1, 0, 60); $s{$fn}{$l} = 1 } }
for my $k (sort keys %s) { print "$k\t", join('|', sort keys %{$s{$k}}), "\n" }
