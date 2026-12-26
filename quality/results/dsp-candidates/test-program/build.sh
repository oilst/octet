# Builds the test program for F10. Set these variables first:
#   E  build/core/_deps/eurorack-src    M  build/core/_deps/modules    (absolute paths)
#   A  a clone of airwindows            C  a clone of CloudSeedCore    (the versions are in docs/specs/F10-more-modules.md)
#   W  an empty folder for the result
: "${E:?}" "${M:?}" "${A:?}" "${C:?}" "${W:?}"; S=$(cd "$(dirname "$0")" && pwd)
O=${1:-o}; X=${2:--O2}; mkdir -p $W/$O; cd $W/$O; rm -f *.o
F="-std=c++20 $X -w -DTEST -DMAX_STR_SIZE=32 -DBUFFER_SIZE=1024 -include $S/compat.h -I$S -I$E -I$M -I$C"
c(){ echo "$1 $2 ${3:--DX=1}"; }
{ for p in ToTape8 Dubly3 Mackity Galactic Verbity2; do for k in "" Proc; do c $A/plugins/LinuxVST/src/$p/$p$k.cpp aw_$p$k.o -DcreateEffectInstance=create_$p; done; done
for f in beads/dsp/processor beads/dsp/synth beads/dsp/mu_law beads/resources beads/dsp/delay_clock beads/dsp/delay_controller beads/dsp/trigger_generator warps/dsp/modulator warps/dsp/filter_bank warps/dsp/oscillator warps/dsp/vocoder warps/resources; do c $E/$f.cc mi_$(echo $f | tr / _).o; done
c $M/stmlib/dsp/units.cc st_units.o; c $M/stmlib/dsp/atan.cc st_atan.o
for f in Parameters DSP/Biquad DSP/RandomBuffer; do c $C/$f.cpp cs_$(basename $f).o; done; c $S/main.cpp main.o; } | xargs -P 10 -L 1 sh -c "clang++ $F -c \$0 -o \$1 \$2 2>&1 | grep -E 'error' | head -5"
clang++ $X *.o -o $W/cand_$O 2>&1 | head -20; ls -la $W/cand_$O
