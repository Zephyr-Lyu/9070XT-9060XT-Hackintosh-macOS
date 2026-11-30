# usage: perl fnrefs.pl <asm> <pattern> : prints "<count> <function>" for every function whose body mentions <pattern>
my ($asm, $pat) = @ARGV; my ($fn, %c);
open my $f, '<', $asm or die;
while (<$f>) { if (/^(_[_A-Za-z0-9.\$]+):$/) { $fn = $1; next } $c{$fn}++ if index($_, $pat) >= 0 }
print "$c{$_} $_\n" for sort keys %c;
