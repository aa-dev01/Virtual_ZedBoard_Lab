"""Read the active synthesis inputs of a Vivado project without invoking Vivado."""
from __future__ import annotations

from contextlib import contextmanager
from dataclasses import dataclass
from pathlib import Path, PureWindowsPath
import re
import stat
import tempfile
import xml.etree.ElementTree as ET
import zipfile
import zlib

MAX_ENTRIES = 4096
MAX_BYTES = 256 * 1024 * 1024
_IDENT_RE = re.compile(r"^[A-Za-z_][A-Za-z0-9_]*$")


@dataclass(frozen=True)
class Source:
    path: Path
    library: str
    vhdl_2008: bool


@dataclass
class VivadoProject:
    path: Path
    archive_root: Path | None
    src_set: str
    constrs_set: str
    top: str | None
    top_lib: str | None
    part: str
    board_part: str
    default_lib: str
    target_language: str
    sources: list[Source]
    constraints: list[Path]

    def label(self, path: Path) -> str:
        return str(path.relative_to(self.archive_root)) if self.archive_root else str(path)


def _extract(path: Path, root: Path) -> Path:
    projects: list[Path] = []
    remaining = MAX_BYTES
    with zipfile.ZipFile(path) as archive:
        infos = archive.infolist()
        if len(infos) > MAX_ENTRIES:
            raise ValueError("too many Vivado archive entries")
        for info in infos:
            name = info.orig_filename.replace("\\", "/")
            if (
                not name
                or "\0" in name
                or name.startswith("/")
                or PureWindowsPath(name).drive
                or ".." in Path(name).parts
                or stat.S_ISLNK(info.external_attr >> 16)
            ):
                raise ValueError(f"unsafe Vivado archive entry: {name!r}")
            dest = (root / name).resolve()
            if not dest.is_relative_to(root):
                raise ValueError(f"archive entry escapes extraction directory: {name!r}")
            if info.is_dir() or name.endswith("/"):
                dest.mkdir(parents=True, exist_ok=True)
                continue
            if info.file_size > remaining:
                raise ValueError("Vivado archive exceeds uncompressed size limit")
            dest.parent.mkdir(parents=True, exist_ok=True)
            with archive.open(info) as src, dest.open("xb") as out:
                while chunk := src.read(65536):
                    remaining -= len(chunk)
                    if remaining < 0:
                        raise ValueError("Vivado archive exceeds uncompressed size limit")
                    out.write(chunk)
            if dest.suffix.lower() == ".xpr":
                projects.append(dest)
    if len(projects) != 1:
        raise ValueError(f"expected exactly one .xpr in archive, found {len(projects)}")
    return projects[0]


def _active_files(fileset: ET.Element, uses: set[str]):
    for entry in fileset.findall("File"):
        attrs = entry.findall("FileInfo/Attr")
        values = {a.get("Name"): a.get("Val", "") for a in attrs}
        if values.get("IsEnabled", "").lower() in {"0", "false"}:
            continue
        if values.get("AutoDisabled", "").lower() in {"1", "true"}:
            continue
        info = entry.find("FileInfo")
        if info is not None:
            values["SFType"] = info.get("SFType", "")
        used = {a.get("Val", "").lower() for a in attrs if a.get("Name") == "UsedIn"}
        if not used or used & uses:
            yield entry.get("Path", ""), values


def _parse(path: Path, root: Path | None, load_constraints: bool) -> VivadoProject:
    xml = ET.parse(path).getroot()
    options = {o.get("Name"): o.get("Val", "") for o in xml.findall("Configuration/Option")}
    runs = xml.findall("Runs/Run")
    run = next(
        (r for r in runs if r.get("Type") == "Ft3:Synth" and r.get("State") == "current"),
        next((r for r in runs if r.get("Id") == "synth_1"), ET.Element("Run")),
    )
    src = run.get("SrcSet", "sources_1")
    con = run.get("ConstrsSet", "constrs_1")
    sets = {(s.get("Name"), s.get("Type")): s for s in xml.findall("FileSets/FileSet")}
    design = sets.get((src, "DesignSrcs"))
    if design is None:
        raise ValueError(f"missing active design source set {src}")
    top_el = design.find("Config/Option[@Name='TopModule']")
    top_val = (top_el.get("Val") or "").strip() if top_el is not None else ""
    if top_val and not _IDENT_RE.fullmatch(top_val):
        raise ValueError(f"invalid Vivado TopModule identifier: {top_val!r}")
    top_lib_el = design.find("Config/Option[@Name='TopLib']")
    top_lib = top_lib_el.get("Val") if top_lib_el is not None else None
    if top_lib and top_lib.lower() in {"xil_defaultlib", "work"}:
        top_lib = "work"
    default = options.get("DefaultLib") or "xil_defaultlib"
    variables = {
        "$PPRDIR": path.parent,
        "$ORIGIN": path.parent,
        "$PSRCDIR": path.with_suffix(".srcs"),
        "$PGENDIR": path.with_suffix(".gen"),
        "$PCACHEDIR": path.with_suffix(".cache"),
        "$PIPUSERFILESDIR": path.with_suffix(".ip_user_files"),
    }

    def resolve(raw: str) -> Path:
        name = raw.replace("\\", "/")
        first, _, tail = name.partition("/")
        if first in variables:
            resolved = (variables[first] / tail).resolve()
        else:
            if PureWindowsPath(name).drive:
                raise ValueError(f"unsupported Windows drive path in Vivado project: {raw!r}")
            resolved = (path.parent / name).resolve()
        if root is not None and not resolved.is_relative_to(root):
            raise ValueError(f"Vivado path escapes archive: {raw} -> {resolved}")
        if not resolved.is_file():
            raise ValueError(f"missing Vivado file: {raw} -> {resolved}")
        return resolved

    files = list(_active_files(design, {"synthesis"}))
    ip = [p for p, _ in files if p.lower().endswith((".xci", ".xcix", ".bd"))]
    if ip:
        raise ValueError(
            f"Unsupported Xilinx/AMD IP or Block Design: {', '.join(ip)}. "
            "GHDL/Verilator compile open VHDL, Verilog and SystemVerilog RTL. "
            "Replace proprietary cores or Block Designs with RTL."
        )
    sources: list[Source] = []
    for raw, attrs in files:
        if not raw.lower().endswith((".vhd", ".vhdl", ".v", ".sv", ".vh", ".svh")):
            continue
        lib = attrs.get("Library") or default
        if lib.lower() in {"xil_defaultlib", "work"}:
            lib = "work"
        if not re.fullmatch(r"[A-Za-z][A-Za-z0-9_]*", lib):
            raise ValueError(f"invalid library {lib!r} for {raw}")
        vhdl_2008 = any(attrs.get(key, "").lower() in {"vhdl2008", "vhdl 2008"} for key in ("SFType", "FileType"))
        sources.append(Source(resolve(raw), lib, vhdl_2008))
    if not sources:
        raise ValueError(f"no active HDL sources in {src}")
    constraints: list[Path] = []
    if load_constraints and (cs := sets.get((con, "Constrs"))) is not None:
        constraints = [
            resolve(p)
            for p, _ in _active_files(cs, {"implementation", "synthesis"})
            if p.lower().endswith(".xdc")
        ]
    return VivadoProject(
        path, root, src, con, top_val or None, top_lib,
        options.get("Part", ""), options.get("BoardPart", ""),
        default, options.get("TargetLanguage", ""), sources, constraints,
    )


@contextmanager
def open_vivado_project(path: Path | str, *, load_constraints: bool = True):
    path = Path(path).resolve()
    with tempfile.TemporaryDirectory(prefix="vzlab-xpr-") as tmp:
        root = None
        try:
            if path.suffix.lower() == ".zip":
                root = Path(tmp).resolve()
                path = _extract(path, root)
            elif path.suffix.lower() != ".xpr":
                raise ValueError("expected a Vivado .xpr or .zip")
            project = _parse(path, root, load_constraints)
        except (ET.ParseError, zipfile.BadZipFile, zlib.error, RuntimeError, EOFError, OSError, LookupError) as exc:
            raise ValueError(f"cannot read Vivado project {path.name}: {exc}") from exc
        yield project
