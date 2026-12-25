#!/usr/bin/env python3
"""The download's start script: how it opens designs and what it says when something is missing."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

SCRIPT = Path(__file__).resolve().parents[2] / "packaging/virtual-zedboard"

with tempfile.TemporaryDirectory() as td:
    root = Path(td) / "Übung 1"
    app = root / "build/app"
    app.mkdir(parents=True)
    shutil.copy(SCRIPT, root)
    for name in ("vzlab-bench-3d", "vzlab-plsim", "vzlabctl"):
        shutil.copy("/usr/bin/true", app / name)
    (root / "scripts").mkdir()
    (root / "scripts/lab.py").write_text("import sys\nprint('\\n'.join(sys.argv[1:]))\n")
    design = root / "my design"
    design.mkdir()
    (design / "top.vhd").write_text("")
    vivado = root / "vivado project"
    vivado.mkdir()
    (vivado / "lab.xpr").write_text("")
    (root / "lab.xpr.zip").write_text("")

    tools = root / "tools"  # a PATH that holds only what is linked into it
    tools.mkdir()
    for name in ("sh", "readlink", "dirname", "uname", "ldd", "awk", "sort", "tr", "bash", "cat"):
        if found := shutil.which(name):
            (tools / name).symlink_to(found)

    def start(*args: str, path: str | None = None) -> subprocess.CompletedProcess[str]:
        return subprocess.run([root / "virtual-zedboard", *args], cwd=root, capture_output=True, text=True,
                              timeout=10, env={**os.environ, "PATH": path or os.environ["PATH"]})

    base = ["--build", str(app), "--profile", "pl"]
    for args, wanted in (
        ([], base),
        (["--software"], [*base, "--software"]),
        (["my design"], [*base, "--rtl", "my design"]),
        (["my design/top.vhd", "--top", "x"], [*base, "--rtl", "my design/top.vhd", "--top", "x"]),
        (["vivado project"], [*base, "--xpr", "vivado project/lab.xpr"]),
        (["lab.xpr.zip"], [*base, "--xpr", "lab.xpr.zip"]),
        (["doctor", "--probe"], ["doctor", "--build", str(app), "--probe"]),
    ):
        result = start(*args)
        assert result.returncode == 0 and result.stdout.splitlines() == wanted, (args, result)

    result = start("my_desing")
    assert result.returncode == 1 and 'called "my_desing"' in result.stderr and not result.stdout, result

    result = start(path=str(tools))
    assert result.returncode == 1 and "Python 3 is not installed" in result.stderr, result
    (tools / "python3").symlink_to(Path(sys.executable).resolve())
    result = start(path=str(tools))
    assert result.returncode == 0 and "needs a C++ compiler" in result.stderr, result
    for args in (["--headless"], ["doctor"]):  # neither compiles anything
        result = start(*args, path=str(tools))
        assert result.returncode == 0 and args[0] in result.stdout.splitlines(), (args, result)
    result = start("my design", path=str(tools))
    assert result.returncode == 1 and "none is installed" in result.stderr and not result.stdout, result
print("PASS download start script")
