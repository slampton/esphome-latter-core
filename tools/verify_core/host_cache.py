"""Persistent content-hash C++20 host object/binary cache and MSVC/GCC toolchain discovery."""

from __future__ import annotations

import contextlib
import hashlib
import os
import re
import tempfile
import threading
from pathlib import Path
from typing import Final

from .common import ROOT, run_trusted_cmd


def _default_host_cache_dir() -> Path:
    explicit = os.environ.get("LATTER_HOST_CACHE_DIR", "").strip()
    if explicit:
        return Path(explicit)
    if os.name == "nt":
        local_app = os.environ.get("LOCALAPPDATA", "").strip()
        if local_app:
            cand = Path(local_app) / "latter_host_test_cache"
            try:
                cand.mkdir(parents=True, exist_ok=True)
                probe = cand / f".probe_{os.getpid()}"
                probe.write_bytes(b"")
                probe.unlink(missing_ok=True)
                return cand
            except OSError:
                pass
        return Path(tempfile.gettempdir()) / "latter_host_test_cache"
    xdg_cache = os.environ.get("XDG_CACHE_HOME", "").strip()
    if xdg_cache:
        return Path(xdg_cache) / "latter_host_test_cache"
    home = Path.home()
    if home.is_dir() and os.access(home, os.W_OK):
        return home / ".cache" / "latter_host_test_cache"
    return Path(tempfile.gettempdir()) / "latter_host_test_cache"


HOST_CACHE_DIR: Final[Path] = _default_host_cache_dir()
MAX_CACHED_OBJS: Final[int] = 2500
MAX_CACHED_BINS: Final[int] = 60

_QUOTED_INCLUDE_RE: Final[re.Pattern[str]] = re.compile(r'^\s*#\s*include\s*"([^"]+)"', re.MULTILINE)
_SEARCH_BASE_DIRS: Final[tuple[Path, ...]] = (
    ROOT / "include",
    ROOT / "components" / "latter_core",
    ROOT / "components" / "latter_ui",
    ROOT / "components" / "latter_beacon",
    ROOT / "tests" / "host",
    ROOT / "tests" / "host" / "stubs" / "esphome",
    ROOT / "tests" / "host" / "stubs" / "idf",
)


def cache_enabled(*, no_cache: bool = False) -> bool:
    """Return True when the persistent host cache (`_default_host_cache_dir()`) should be used."""
    if no_cache:
        return False
    if os.environ.get("LATTER_DISABLE_HOST_CACHE") == "1":
        return False
    return os.environ.get("CI", "").lower() != "true"


class HeaderDigestIndex:
    """Thread-safe transitive SHA-256 digest index over local C/C++ sources and quoted headers."""

    def __init__(self, root: Path = ROOT) -> None:
        self._root_abs = os.path.abspath(root)
        self._search_bases = tuple(os.path.abspath(d) for d in _SEARCH_BASE_DIRS)
        self._file_sha: dict[str, str] = {}
        self._direct_includes: dict[str, tuple[str, ...]] = {}
        self._closure_sha: dict[str, str] = {}
        self._lock = threading.Lock()

    def _resolve_include(self, parent_abs: str, inc_spec: str) -> str | None:
        for base in (parent_abs, *self._search_bases):
            cand = os.path.normpath(os.path.join(base, inc_spec))
            if cand.startswith(self._root_abs + os.sep) and os.path.isfile(cand):
                return cand
        return None

    def _scan_file(self, abs_path: str) -> tuple[str, tuple[str, ...]]:
        cached_sha = self._file_sha.get(abs_path)
        if cached_sha is not None:
            return cached_sha, self._direct_includes[abs_path]

        raw = Path(abs_path).read_bytes()
        digest = hashlib.sha256(raw).hexdigest()
        text = raw.decode("utf-8", errors="replace")
        parent_abs = os.path.dirname(abs_path)
        resolved_incs: list[str] = []
        if "#include" in text or "# include" in text:
            for match in _QUOTED_INCLUDE_RE.finditer(text):
                inc_abs = self._resolve_include(parent_abs, match.group(1))
                if inc_abs is not None:
                    resolved_incs.append(inc_abs)
        inc_tuple = tuple(dict.fromkeys(resolved_incs))
        self._file_sha[abs_path] = digest
        self._direct_includes[abs_path] = inc_tuple
        return digest, inc_tuple

    def transitive_digest(self, src_path: Path) -> str:
        """Return deterministic SHA-256 of `src_path` plus all reachable local quoted headers."""
        abs_src = os.path.abspath(src_path)
        with self._lock:
            cached = self._closure_sha.get(abs_src)
            if cached is not None:
                return cached

            visited: set[str] = set()
            stack: list[str] = [abs_src]
            while stack:
                cur = stack.pop()
                if cur in visited or not os.path.isfile(cur):
                    continue
                visited.add(cur)
                _, incs = self._scan_file(cur)
                for inc in incs:
                    if inc not in visited:
                        stack.append(inc)

            hasher = hashlib.sha256()
            for member in sorted(visited):
                rel_key = os.path.relpath(member, self._root_abs).replace("\\", "/")
                hasher.update(rel_key.encode("utf-8"))
                hasher.update(b"\0")
                hasher.update(self._file_sha[member].encode("ascii"))
                hasher.update(b"\n")
            closure = hasher.hexdigest()
            self._closure_sha[abs_src] = closure
            return closure


def compute_obj_key(
    compiler_id: str,
    flags: tuple[str, ...],
    defs: tuple[str, ...],
    src_rel: str,
    transitive_digest: str,
) -> str:
    """Compute a deterministic SHA-256 cache key for a single compiled object."""
    payload = "\0".join(
        (
            "obj_v1",
            compiler_id,
            " ".join(flags),
            " ".join(sorted(defs)),
            src_rel.replace("\\", "/"),
            transitive_digest,
        )
    )
    return hashlib.sha256(payload.encode("utf-8")).hexdigest()


def compute_bin_key(
    compiler_id: str,
    link_flags: tuple[str, ...],
    obj_keys: list[str],
) -> str:
    """Compute a deterministic SHA-256 cache key for a linked host test binary."""
    payload = "\0".join(("bin_v1", compiler_id, " ".join(link_flags), *obj_keys))
    return hashlib.sha256(payload.encode("utf-8")).hexdigest()


def cached_obj_path(cache_root: Path, obj_key: str, obj_ext: str) -> Path:
    return cache_root / "objs" / obj_key[:2] / f"{obj_key}{obj_ext}"


def cached_bin_path(cache_root: Path, geom_lbl: str, bin_key: str, exe_ext: str) -> Path:
    return cache_root / "bins" / f"{geom_lbl}_{bin_key[:16]}{exe_ext}"


def make_unique_tmp_path(dst_path: Path) -> Path:
    dst_path.parent.mkdir(parents=True, exist_ok=True)
    stem = f"{dst_path.stem}.{os.getpid()}.{threading.get_ident()}.tmp"
    return dst_path.with_name(f"{stem}{dst_path.suffix}")


def atomic_store_file(tmp_path: Path, dst_path: Path) -> None:
    """Atomically move `tmp_path` into `dst_path`, tolerating concurrent writers."""
    dst_path.parent.mkdir(parents=True, exist_ok=True)
    try:
        os.replace(tmp_path, dst_path)
    except OSError:
        if dst_path.is_file():
            with contextlib.suppress(OSError):
                tmp_path.unlink()
        else:
            raise


def _prune_dir_by_mtime(base_dir: Path, max_files: int, *, recursive: bool) -> None:
    if not base_dir.is_dir():
        return
    entries: list[tuple[float, Path]] = []
    if recursive:
        for cur_root, _, filenames in os.walk(base_dir):
            rpath = Path(cur_root)
            for fname in filenames:
                if ".tmp." in fname or fname.endswith(".tmp"):
                    continue
                fp = rpath / fname
                with contextlib.suppress(OSError):
                    entries.append((fp.stat().st_mtime, fp))
    else:
        for fp in base_dir.iterdir():
            if not fp.is_file() or ".tmp." in fp.name:
                continue
            with contextlib.suppress(OSError):
                entries.append((fp.stat().st_mtime, fp))
    if len(entries) <= max_files:
        return
    entries.sort(key=lambda item: item[0])
    for _, stale in entries[: len(entries) - max_files]:
        with contextlib.suppress(OSError):
            stale.unlink()


def prune_host_cache(cache_root: Path = HOST_CACHE_DIR) -> None:
    """Keep the persistent host cache (`_default_host_cache_dir()`) bounded in size across repeated local runs."""
    _prune_dir_by_mtime(cache_root / "objs", MAX_CACHED_OBJS, recursive=True)
    _prune_dir_by_mtime(cache_root / "bins", MAX_CACHED_BINS, recursive=False)


def get_gpp_banner(gpp: str) -> str:
    """Return a concise compiler identity string for GCC/Clang cache keying."""
    res = run_trusted_cmd([gpp, "--version"])
    first_line = ((res.stdout or res.stderr).splitlines() or [gpp])[0].strip()
    return f"{Path(gpp).name}:{first_line}"


def find_msvc_vcvars() -> Path | None:
    """Locate MSVC `vcvars64.bat` via `vswhere.exe` first, then standard VS install paths."""
    pf86 = os.environ.get("PROGRAMFILES(X86)", r"C:\Program Files (x86)")
    vswhere = Path(pf86) / "Microsoft Visual Studio" / "Installer" / "vswhere.exe"
    if vswhere.is_file():
        res = run_trusted_cmd(
            [
                str(vswhere),
                "-latest",
                "-products",
                "*",
                "-requires",
                "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
                "-property",
                "installationPath",
            ]
        )
        if res.returncode == 0:
            for line in res.stdout.splitlines():
                inst = line.strip()
                if not inst:
                    continue
                cand = Path(inst) / "VC" / "Auxiliary" / "Build" / "vcvars64.bat"
                if cand.is_file():
                    return cand

    editions = ("BuildTools", "Community", "Professional", "Enterprise")
    roots = (
        Path(pf86) / "Microsoft Visual Studio",
        Path(os.environ.get("PROGRAMFILES", r"C:\Program Files")) / "Microsoft Visual Studio",
    )
    for vs_root in roots:
        for ver in ("18", "2022"):
            for ed in editions:
                cand = vs_root / ver / ed / "VC" / "Auxiliary" / "Build" / "vcvars64.bat"
                if cand.is_file():
                    return cand
    return None


def capture_msvc_env(vcvars: Path) -> tuple[dict[str, str], str]:
    """Invoke `vcvars64.bat` once and return `(msvc_env, cl_compiler_banner)`."""
    marker = "__LATTER_VCVARS_ENV_START__"
    with tempfile.TemporaryDirectory(prefix="latter_vcvars_") as td:
        batch_path = Path(td) / "capture_env.cmd"
        batch_path.write_text(
            f'@echo off\r\ncall "{vcvars}" >nul || exit /b 1\r\necho {marker}\r\nset\r\n',
            encoding="utf-8",
        )
        res = run_trusted_cmd(["cmd.exe", "/d", "/c", str(batch_path)])
    if res.returncode != 0:
        detail = (res.stderr or res.stdout).strip()
        raise RuntimeError(f"vcvars64.bat failed ({vcvars}): {detail}")

    env: dict[str, str] = {}
    in_env = False
    for raw_line in res.stdout.splitlines():
        if raw_line.strip() == marker:
            in_env = True
            continue
        if in_env and "=" in raw_line:
            k, v = raw_line.split("=", 1)
            if k:
                env[k] = v

    banner_res = run_trusted_cmd(["cl.exe"], env=env)
    banner_lines = [ln.strip() for ln in (banner_res.stderr or banner_res.stdout).splitlines() if ln.strip()]
    compiler_id = f"msvc:{banner_lines[0]}" if banner_lines else f"msvc:{vcvars}"
    return env, compiler_id
