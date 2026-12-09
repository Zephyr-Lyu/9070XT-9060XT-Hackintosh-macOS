# Navi48Bringup 0.0.981: the per-application VRAM caps become the whole VRAM (as Linux amdgpu: no per-process cap).
#   n1c_query_info: group cap total/2 -> total; session cap total/8*3 -> total (what Metal reports as recommendedMaxWorkingSetSize)
#   n1c_bo_create : the same two caps where an allocation is admitted
# Each site: virtual address, the bytes that MUST be there, the replacement (same length, whole instructions).
use strict;
my ($file) = @ARGV;
my @sites = (
  [0x7e040, "48d1ea",   "0f1f00",   "query_info: shrq %rdx (group cap = total/2)        -> nop"],
  [0x7e043, "48c1ef03", "0f1f4000", "query_info: shrq \$3,%rdi                             -> nop"],
  [0x7e051, "488d047f", "4889f890", "query_info: leaq (%rdi,%rdi,2),%rax (cap = 3/8)      -> movq %rdi,%rax; nop"],
  [0x7e832, "49d1e8",   "0f1f00",   "bo_create : shrq %r8 (group cap = total/2)          -> nop"],
  [0x7e875, "49c1e803", "0f1f4000", "bo_create : shrq \$3,%r8                              -> nop"],
  [0x7e879, "4b8d3440", "4c89c690", "bo_create : leaq (%r8,%r8,2),%rsi (session cap 3/8) -> movq %r8,%rsi; nop"],
);
my ($addr, $off);
for (`otool -l "$file"`) { if (/sectname __text/ .. /reserved2/) { $addr = hex($1) if /^\s*addr (0x[0-9a-f]+)/; $off = $1 if /^\s*offset (\d+)/; } }
die "no __text section\n" unless defined $addr && defined $off;
open my $f, '+<:raw', $file or die "$file: $!";
for my $s (@sites) { seek $f, $s->[0] - $addr + $off, 0; read $f, my $b, length($s->[1]) / 2; die sprintf("0x%x: found %s, expected %s: NOT this kext build, nothing changed\n", $s->[0], unpack("H*", $b), $s->[1]) unless unpack("H*", $b) eq $s->[1]; }
for my $s (@sites) { seek $f, $s->[0] - $addr + $off, 0; print $f pack("H*", $s->[2]); printf "0x%x  %s\n", $s->[0], $s->[3]; }
close $f;
