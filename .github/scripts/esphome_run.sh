#!/usr/bin/env bash
# Run an esphome command for CI: retry up to ATTEMPTS times (config validation fetches remote files and can
# hit a network hiccup), and on each failure emit a concise GitHub Actions annotation highlighting the actual
# compiler/config/linker error lines (avoiding burial under noisy third-party warnings like esp-tflite-micro).
#
# Usage: ATTEMPTS=2 .github/scripts/esphome_run.sh "<title>" config examples/foo.yaml
set -o pipefail
title="$1"
shift
attempts="${ATTEMPTS:-1}"
log_file=$(mktemp /tmp/esphome.XXXXXX.log)
trap 'rm -f "$log_file"' EXIT
for ((attempt = 1; attempt <= attempts; attempt++)); do
  if esphome "$@" 2>&1 | tee "$log_file"; then
    exit 0
  fi
  level=error
  if ((attempt < attempts)); then
    level=warning
  fi
  python3 - "$level" "$title" "$attempt" "$attempts" "$log_file" <<'PY'
import re
import sys
from pathlib import Path

level, title, attempt, attempts, log_path = sys.argv[1:6]
raw = Path(log_path).read_text(encoding="utf-8", errors="replace")
clean = re.sub(r"\x1b\[[0-9;]*[A-Za-z]", "", raw)
lines = clean.splitlines()

ERR_RE = re.compile(
    r"(?:^FAILED:\s|:\s*(?:fatal\s+)?error:|static assertion failed|"
    r"Failed config|Traceback \(most recent call last\):|"
    r"collect2:\s*error:|undefined reference to|ld returned \d+ exit status|"
    r"^ERROR\s)"
)

picked: set[int] = set()
for idx, ln in enumerate(lines):
    if ERR_RE.search(ln):
        for j in range(max(0, idx - 1), min(len(lines), idx + 3)):
            picked.add(j)

if picked:
    out_lines = [lines[i] for i in sorted(picked)][:60]
else:
    out_lines = lines[-60:]

body = "\n".join(out_lines)
body = body.replace("%", "%25").replace("\r", "%0D").replace("\n", "%0A")
print(f"::{level} title={title} (attempt {attempt}/{attempts})::{body}")
PY
done
exit 1
