"""Check that the training of a PGO build does not remove the books (*.pgo) of the user."""
from pathlib import Path
import re

root = Path(__file__).resolve().parents[1]
bad = []
for name in ("src/Makefile", "src/NMakefile", ".github/ci/build-pgo.sh"):
    for number, line in enumerate((root / name).read_text(encoding="utf-8").splitlines(), 1):
        if re.search(r"\b(?:del|rm)\s", line) and re.search(r"\*\.pgo|pgo-book\.dat\*|\bbook\.pgo", line):
            bad.append(f"{name}:{number} {line.strip()}")
if bad:
    raise SystemExit("\n".join(bad))
