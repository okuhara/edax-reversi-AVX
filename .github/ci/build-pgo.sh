#!/bin/bash
# Build one program (exe) or one library (lib) of src/Makefile with a profile (PGO) and check it.
#   usage: build-pgo.sh exe|lib <ARCH of src/Makefile> linux|osx <evidence folder> [<compiler command>]
# 1. an instrumented build, 2. training runs with one thread (so that the profile of the search is reproducible) and, for a
# program, a run of the book functions with several threads (src/pgo-book.txt), 3. the final build
# with the profile, 4. the same positions again: no wrong move or score, and the same number of nodes.
# It stops when the final build does not find the profile. The result is bin/<name of src/Makefile>.
# The machine has to run the ARCH (x86-64-v4: AVX-512).
set -euo pipefail

kind=$1 arch=$2 os=$3 out=$4
root=$(cd "$(dirname "$0")/../.." && pwd)
mkdir -p "$out"
out=$(cd "$out" && pwd)
src=$root/src bin=$root/bin
case $os in
    linux)
        compiler=${5:-gcc} comp=gcc exe=lEdax-$arch lib=libedax-$arch.so
        generate='-fprofile-generate -fprofile-update=atomic'
        use='-fprofile-use -fprofile-correction -Werror=missing-profile -Werror=coverage-mismatch'
        ;;
    osx)
        compiler=${5:-clang} comp=clang exe=mEdax-$arch lib=libedax-$arch.dylib
        generate='-fprofile-instr-generate'
        use='-fprofile-instr-use=edax.profdata -Werror=profile-instr-out-of-date -Werror=profile-instr-unprofiled'
        export LLVM_PROFILE_FILE="$bin/train-%p.profraw"
        ;;
    *) echo "unknown OS $os" >&2; exit 1 ;;
esac
if [ "$arch" = x86-64-v4 ]; then
    for flag in avx512f avx512bw avx512cd avx512dq avx512vl; do
        grep -m1 '^flags' /proc/cpuinfo | grep -qw "$flag" || { echo "this machine has no $flag: run the job again" >&2; exit 1; }
    done
fi

run() {	# run <log> <command...>: the command and its output in the log, the end of the log when it fails
    local log=$out/$1
    shift
    printf '%q ' "$@" > "$log"
    printf '\n' >> "$log"
    "$@" >> "$log" 2>&1 < /dev/null || { tail -60 "$log" >&2; return 1; }
}
sha() { shasum -a 256 "$1" | cut -d' ' -f1; }
args=(ARCH="$arch" COMP="$comp" OS="$os")

if [ "$kind" = exe ]; then
    train=$(mktemp -d "$bin/train.XXXXXXXX")
    trap 'rm -rf -- "$train"' EXIT
    program=$exe
    build() { run "$1" make -C "$src" pgo-rebuild "${args[@]}" CC="$compiler" PGO_USE="$2"; }
    solve() {
        (cd "$train" && run "$1" "$bin/$exe" -eval-file "$bin/data/eval.dat" -n 1 -l 60 -book-usage off -book-file pgo-book.dat -solve "$root/problem/fforum-20-39.obf")
        grep -Fq '20 positions; 0 erroneous move; 0 erroneous score;' "$out/$1"
    }
    nodes() { grep -oE 'obf: [0-9]+ nodes' "$out/$1"; }
else
    program=$lib
    build() { run "$1" make -C "$src" libbuild "${args[@]}" CC="$compiler $2"; }
    solve() {
        local log=$1 name work
        work=$(mktemp -d)	# (a new folder for each run, left to the runner)
        mkdir -p "$work/data"
        cp "$bin/data/eval.dat" "$work/data/"
        if [ "$os" = linux ]; then
            name=$lib
            cp "$bin/$lib" "$work/"
            gcc -O1 -D_GNU_SOURCE "$root/tests/libedax_test.c" -L"$bin" "-l:$lib" -Wl,-rpath,'$ORIGIN' -ldl -o "$work/api"
        else
            name=libedax.universal.dylib	# (the install name of the library)
            cp "$bin/$lib" "$work/$name"
            $compiler -O1 "$root/tests/libedax_test.c" "$work/$name" -Wl,-rpath,@loader_path -o "$work/api"
        fi
        (cd "$work" && run "$log" ./api "./$name" bench 20 1 && run "api-$log" ./api "./$name")
        grep -Eq '^bench: 20 positions, [1-9][0-9]* nodes,' "$out/$log"
        grep -Eq '^[1-9][0-9]* checks, 0 failures' "$out/api-$log"
    }
    nodes() { grep -oE '^bench: 20 positions, [0-9]+ nodes' "$out/$1"; }
fi

clean() { rm -f -- "${bin:?}"/*.gcda "${bin:?}"/*.profraw "${src:?}"/edax.profdata; }

clean
build instrument.txt "$generate"
instrumented=$(sha "$bin/$program")
solve train-solve.txt
if [ "$kind" = exe ]; then
    (cd "$train" && run train-play.txt "$bin/$exe" -eval-file "$bin/data/eval.dat" -n 1 -l 18 -auto-store on -auto-start on -repeat 2 -auto-quit on -mode 2 -book-file pgo-book.dat)
    [ "$(grep -Fc '*** Game Over ***' "$out/train-play.txt")" -eq 2 ]
    (cd "$train" && "$bin/$exe" -eval-file "$bin/data/eval.dat" -n 4 -l 1 -h 14 -verbose 0 -book-file book.pgo < "$src/pgo-book.txt" > "$out/train-book.txt" 2>&1) || { tail -60 "$out/train-book.txt" >&2; exit 1; }
fi

shopt -s nullglob
if [ "$os" = linux ]; then
    profiles=("$bin"/*.gcda)
else
    raw=("$bin"/train-*.profraw)
    [ ${#raw[@]} -gt 0 ]
    run merge.txt xcrun llvm-profdata merge -o "$src/edax.profdata" "${raw[@]}"
    run profile.txt xcrun llvm-profdata show --counts "$src/edax.profdata"
    profiles=("$src/edax.profdata")
fi
[ ${#profiles[@]} -gt 0 ] && [ -s "${profiles[0]}" ]
shasum -a 256 "${profiles[@]}" > "$out/profile-sha256.txt"

build final-link.txt "$use"
[ "$(sha "$bin/$program")" != "$instrumented" ]
if grep -aqE '\.gcda|__llvm_prf_(cnts|data)' "$bin/$program"; then echo "$program still holds the code of the profile" >&2; exit 1; fi
solve final-solve.txt
clean
trained=$(nodes train-solve.txt)
final=$(nodes final-solve.txt)
[ "$trained" = "$final" ] || { echo "$program: $trained in the training, $final in the final build" >&2; exit 1; }
printf 'PGO %s sha256=%s %s\n' "$program" "$(sha "$bin/$program")" "$final" | tee "$out/result.txt"
