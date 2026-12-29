"""Exercise native search recording I/O without a display."""
from pathlib import Path
import signal
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET


def fail(*args, message=b"", **options):
    p = subprocess.run([sys.argv[1], *args], capture_output=True, timeout=20, **options)
    assert p.returncode > 0 and not p.stdout and p.stderr and message in p.stderr, (args, p)


with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    tape = root / "native search.tape"
    # Competing publishers must leave exactly one complete replayable session.
    cmd = [sys.argv[1], "--verify", "--record", tape]
    writers = [subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE) for _ in range(2)]
    results = [writer.communicate(timeout=20) for writer in writers]
    assert sorted(writer.returncode for writer in writers) == [0, 1], results
    assert list(root.iterdir()) == [tape]
    expected = tape.read_bytes()
    assert expected.startswith(b"TESSEL/2 ") and expected.endswith(b"finish\n")
    svg = subprocess.check_output([sys.argv[1], "--replay", tape], timeout=20)
    assert "#99999" in "".join(ET.fromstring(svg).itertext())
    fail("--verify", "--record", tape, message=b"new path")
    assert tape.read_bytes() == expected

    source = root / "source.txt"
    original = "行 1\n行 2".encode()
    source.write_bytes(original)
    for target in (source, tape, root):
        fail("--record", target, "unused-font", source, message=b"new path")
    if sys.platform.startswith("linux"):
        import os
        import resource

        alias = root / "alias"
        os.link(source, alias)
        fail("--record", alias, "unused-font", source, message=b"new path")
        alias.unlink()
        alias.symlink_to(source)
        fail("--verify", "--record", alias, message=b"new path")
        assert alias.is_symlink()
        alias.unlink()
        missing = root / "missing"
        alias.symlink_to(missing)
        fail("--verify", "--record", alias, message=b"new path")
        assert alias.is_symlink() and not missing.exists()
        alias.unlink()

        def limit_writes():
            signal.signal(signal.SIGXFSZ, signal.SIG_IGN)
            resource.setrlimit(resource.RLIMIT_FSIZE, (128, 128))

        # Force a short write followed by EFBIG, without filling the disk.
        fail("--verify", "--record", missing, message=b"write recording", preexec_fn=limit_writes)
        assert not missing.exists()
    assert source.read_bytes() == original and tape.read_bytes() == expected
    assert set(root.iterdir()) == {source, tape}
    fail("--replay", root)
    fail("--replay", root / "absent.tape")
    tape.write_bytes(b"")
    fail("--replay", tape, message=b"empty recording")
    tape.write_bytes(expected[:-5])
    fail("--replay", tape)
    with tape.open("wb") as f:
        f.truncate(64 * 1024 * 1024 + 1)
    fail("--replay", tape, message=b"recording too large")
