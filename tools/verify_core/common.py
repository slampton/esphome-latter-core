"""Shared constants, C++ comment/string strippers, subprocess runner, and board_facts re-exports."""

from __future__ import annotations

import os
import re
import shutil
import subprocess
import sys
from functools import cache
from pathlib import Path
from typing import Final

_TOOLS_DIR = str(Path(__file__).resolve().parent.parent)
if _TOOLS_DIR not in sys.path:
    sys.path.insert(0, _TOOLS_DIR)

from board_facts import (  # noqa: E402
    CORE_BOOL_FALSE,
    CORE_BOOL_TRUE,
    CORE_SECTION_FLAG_MAP,
    INCLUDE_RE,
    MAX_SUB_PASSES,
    STRAPPING_PINS,
    collect_yaml_include_chain,
    device_for_board,
    expand_local_yaml_includes,
    extract_substitutions,
    norm_core_val,
    parse_latter_core_block,
    parse_latter_core_dict,
    parse_latter_core_flags,
    read_utf8_cached,
    resolve_substitutions,
    strip_yaml_comments,
    strip_yaml_comments_keep_lines,
)
from board_facts import REPO_ROOT as ROOT  # noqa: E402

__all__ = [
    "BANNED_TERMS_RE",
    "CORE_BOOL_FALSE",
    "CORE_BOOL_TRUE",
    "CORE_SECTION_FLAG_MAP",
    "CPP_TOKEN_RE",
    "DEFAULT_CMD_TIMEOUT_S",
    "DEVICE_SLUG_RE",
    "INCLUDE_RE",
    "LOSSY_UI_RE",
    "MAX_SUB_PASSES",
    "RAW_IT_DRAW_RE",
    "REQUIRED_BOARD_FLAGS",
    "ROOT",
    "SKIP_DIRS",
    "STRAPPING_PINS",
    "TEXT_EXTS",
    "collect_yaml_include_chain",
    "device_for_board",
    "expand_local_yaml_includes",
    "extract_substitutions",
    "iter_repo_files",
    "norm_core_val",
    "parse_latter_core_block",
    "parse_latter_core_dict",
    "parse_latter_core_flags",
    "read_text_cached",
    "resolve_substitutions",
    "run_trusted_cmd",
    "strip_cpp_comments",
    "strip_cpp_comments_cached",
    "strip_cpp_strings_and_comments",
    "strip_cpp_strings_and_comments_cached",
    "strip_yaml_comments",
    "strip_yaml_comments_cached",
    "strip_yaml_comments_keep_lines",
]

SKIP_DIRS: Final[frozenset[str]] = frozenset(
    {
        ".git",
        "__pycache__",
        ".pytest_cache",
        ".mypy_cache",
        ".ruff_cache",
        ".esphome",
        "node_modules",
        ".venv",
        "venv",
    }
)
TEXT_EXTS: Final[frozenset[str]] = frozenset(
    {".yaml", ".yml", ".h", ".hpp", ".cpp", ".c", ".py", ".json", ".md", ".sh", ".html"}
)

REQUIRED_BOARD_FLAGS: Final[tuple[str, ...]] = (
    "LATTER_SCREEN_W",
    "LATTER_SCREEN_H",
    "LATTER_ROUND_DISPLAY",
    "LATTER_HAS_IMU",
    "LATTER_HAS_BATTERY",
    "LATTER_IS_STATIONARY",
    "LATTER_IS_WEARABLE",
    "LATTER_PANEL_IPS",
    "LATTER_PANEL_PPI",
)

LOSSY_UI_RE: Final[re.Pattern[str]] = re.compile(
    r"\bit\.(?:image|draw_pixels_at)\s*\(|0x[cC]718\b|0x[eE]79[cC]\b"
)
RAW_IT_DRAW_RE: Final[re.Pattern[str]] = re.compile(
    r"(?<![\w.>])it\.(?:line|rectangle|filled_rectangle|circle|filled_circle|triangle|filled_triangle|print|printf)\s*\("
)
BANNED_TERMS_RE: Final[re.Pattern[str]] = re.compile(r"\b(households?|fleets?)\b", re.IGNORECASE)
DEVICE_SLUG_RE: Final[re.Pattern[str]] = re.compile(
    r"\b(?:pocket-assistant|wrist-assist|mobile-assistant|remote-assistant|desk-assistant)\b",
    re.IGNORECASE,
)
CPP_TOKEN_RE: Final[re.Pattern[str]] = re.compile(
    r'"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'|/\*[\s\S]*?\*/|//[^\n]*'
)
DEFAULT_CMD_TIMEOUT_S: Final[float] = 180.0


def run_trusted_cmd(
    cmd: list[str],
    *,
    cwd: Path | None = None,
    env: dict[str, str] | None = None,
    timeout: float | None = DEFAULT_CMD_TIMEOUT_S,
) -> subprocess.CompletedProcess[str]:
    """Execute a trusted verification tool or host compiler command with bounded timeout."""
    resolved_cmd = cmd
    if os.name == "nt" and env and cmd and not os.path.isabs(cmd[0]):
        env_path = next((v for k, v in env.items() if k.lower() == "path"), None)
        if env_path and (exe := shutil.which(cmd[0], path=env_path)):
            resolved_cmd = [exe, *cmd[1:]]
    try:
        return subprocess.run(  # noqa: S603, RUF100
            resolved_cmd,
            cwd=cwd,
            env=env,
            stdin=subprocess.DEVNULL,
            capture_output=True,
            text=True,
            timeout=timeout,
            check=False,
        )
    except subprocess.TimeoutExpired as exc:
        out = (
            exc.stdout.decode("utf-8", errors="replace")
            if isinstance(exc.stdout, bytes)
            else (exc.stdout or "")
        )
        err = (
            exc.stderr.decode("utf-8", errors="replace")
            if isinstance(exc.stderr, bytes)
            else (exc.stderr or "")
        )
        msg = f"Command timed out after {timeout}s: {' '.join(cmd)}"
        err = f"{err}\n{msg}".strip() if err else msg
        return subprocess.CompletedProcess(args=cmd, returncode=124, stdout=out, stderr=err)


def iter_repo_files(base: Path) -> list[Path]:
    """Return sorted regular files under `base`, skipping build/cache directories."""
    if not base.is_dir():
        return []
    files: list[Path] = []
    for cur_root, dirnames, filenames in os.walk(base):
        dirnames[:] = sorted(d for d in dirnames if d not in SKIP_DIRS)
        root_path = Path(cur_root)
        files.extend(root_path / fname for fname in sorted(filenames))
    return files


def read_text_cached(path: Path) -> str:
    """Read a UTF-8 file with process-lifetime in-memory caching."""
    return read_utf8_cached(os.path.abspath(path))


@cache
def _strip_cpp_comments_resolved(abs_path: str) -> str:
    return strip_cpp_comments(read_utf8_cached(abs_path))


def strip_cpp_comments_cached(path: Path) -> str:
    """Return comment-stripped C/C++ source for `path` with in-memory caching."""
    return _strip_cpp_comments_resolved(os.path.abspath(path))


@cache
def _strip_cpp_strings_and_comments_resolved(abs_path: str) -> str:
    return strip_cpp_strings_and_comments(read_utf8_cached(abs_path))


def strip_cpp_strings_and_comments_cached(path: Path) -> str:
    """Return string- and comment-masked C/C++ source for `path` with caching."""
    return _strip_cpp_strings_and_comments_resolved(os.path.abspath(path))


@cache
def _strip_yaml_comments_resolved(abs_path: str) -> str:
    return strip_yaml_comments(read_utf8_cached(abs_path))


def strip_yaml_comments_cached(path: Path) -> str:
    """Return comment-stripped YAML for `path` with in-memory caching."""
    return _strip_yaml_comments_resolved(os.path.abspath(path))


def strip_cpp_comments(text: str) -> str:
    """Strip C and C++ comments while preserving newline counts inside block comments."""
    no_block = re.sub(r"/\*.*?\*/", lambda m: "\n" * m.group(0).count("\n"), text, flags=re.DOTALL)
    return re.sub(r"//[^\n]*", "", no_block)


def strip_cpp_strings_and_comments(text: str) -> str:
    """Mask C++ comments and single-line string/char literals while preserving exact line count."""

    def _repl(m: re.Match[str]) -> str:
        tok = m.group(0)
        if tok.startswith('"'):
            return '"' + (" " * max(0, len(tok) - 2)) + '"'
        if tok.startswith("'"):
            return "' '"
        if tok.startswith("/*"):
            return "\n" * tok.count("\n")
        return ""

    return CPP_TOKEN_RE.sub(_repl, text)
