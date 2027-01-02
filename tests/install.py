"""Exercise the installed package from fresh CMake and Cargo projects after moving it."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def verify(root):
    cmake, build, config, bindir, libdir, datadir, includedir, gui, c23, cargo, component = sys.argv[1:]
    build = Path(build)
    repo = Path(__file__).resolve().parents[1]
    suffix = ".exe" if os.name == "nt" else ""
    env = os.environ.copy()
    for name in ("DESTDIR", "LD_LIBRARY_PATH", "DYLD_LIBRARY_PATH", "CocktailTessel_DIR", "TESSEL_LIB_DIR"):
        env.pop(name, None)
    config_args = ["--config", config] if config else []

    def run(*cmd, **kw):
        return subprocess.run(cmd, check=True, cwd=root, env=env, **kw)

    stage = root / "stage"
    prefix = root / "moved sdk"
    for dest in (bindir, libdir, datadir, includedir):
        if Path(dest).is_absolute() or ".." in Path(dest).parts:
            raise ValueError(f"Install destination outside the test prefix: {dest}")
    # A component install leaves the user's full install_manifest.txt intact.
    run(cmake, "--install", build, "--prefix", stage, "--component", component, *config_args)
    stage.rename(prefix)
    share = prefix / datadir / "CocktailTessel"
    crate = share / "rust"
    for name in ("LICENSE", "NOTICE"):
        expected = (repo / name).read_bytes()
        for dest in (share, crate):
            assert expected and (dest / name).read_bytes() == expected, dest / name
    assert 'license = "Apache-2.0"' in (crate / "Cargo.toml").read_text(encoding="utf-8").splitlines()
    lib = prefix / libdir
    package = lib / "cmake" / "CocktailTessel"
    assert (package / "CocktailTesselConfig.cmake").is_file()
    for path in package.glob("*.cmake"):
        text = path.read_text(encoding="utf-8")
        for original in (repo, build, stage):
            assert original.as_posix() not in text, (path, original)
    if os.name == "nt":
        env["PATH"] = str(prefix / bindir) + os.pathsep + env["PATH"]

    data = root / "rows.txt"
    data.write_bytes("\ufeff铅笔\r\n蓝色钢笔\r\n橡皮\n蓝色钢笔".encode())

    def pick(binary):
        tape = root / "file search.tape"
        out = run(str(binary) + suffix, "--search-pick", data, "蓝", "2", "--record", tape, stdout=subprocess.PIPE)
        assert out.stdout.splitlines() == ["4\t蓝色钢笔".encode()], out.stdout
        replay = run(str(binary) + suffix, "--search-replay", tape, data, stdout=subprocess.PIPE)
        assert replay.stdout == out.stdout
        tape.unlink()

    tools = prefix / bindir / "tessel"
    sample = prefix / datadir / "CocktailTessel" / "fast" / "lemon.fast"
    fast = run(tools / ("tessel-fast" + suffix), sample, "--set", "runtime", "Java 25",
               "--click", "cherry", "--svg", stdout=subprocess.PIPE)
    assert b"Java 25" in fast.stdout and "樱庭物语".encode() in fast.stdout
    phone = run(tools / ("tessel-fast" + suffix), sample, "--theme", "Dark", "--size", "420", "810",
                "--click", "library", "--query", "search", "forge", "--svg", stdout=subprocess.PIPE)
    assert b"#17181b" in phone.stdout and "机械工坊".encode() in phone.stdout
    assert "高山生存".encode() not in phone.stdout
    run(tools / ("tessel-fast" + suffix), sample.with_name("adaptive.fast"), "--size", "360", "420",
        "--click", "dark", "--query", "query", "樱", "--click", "petal")
    inbox = run(tools / ("tessel-fast" + suffix), sample, "--click", "identity", "--key", "Enter",
                "--key", "Tab", "--key", "Enter", "--advance", "3200", "--click", "notices",
                "--svg", stdout=subprocess.PIPE)
    assert "已切换本地用户".encode() in inbox.stdout and "通知中心".encode() in inbox.stdout
    draft = run(tools / ("tessel-fast" + suffix), sample.with_name("navigation.fast"), "--click", "more",
                "--key", "Enter", "--key", "Tab", "--key", "Enter", "--svg", stdout=subprocess.PIPE)
    assert "草稿已保存".encode() in draft.stdout
    sample_lines = root / "example lines.txt"
    sample_lines.write_text("apple\npear\nlemon\n", encoding="utf8")
    matched = run(tools / ("tessel-fast" + suffix), sample.with_name("list.fast"),
                  "--lines", "files", sample_lines, "--query", "query", "lem", "--key", "Down",
                  "--key", "Enter", "--svg", stdout=subprocess.PIPE)
    assert b"apple" not in matched.stdout and matched.stdout.count(b">lemon<") == 2
    catalog = root / "example catalog.txt"
    catalog.write_text("lemon-instances-v1\ninstance 山谷\ninstance 林地\nmods test.jar\n", encoding="utf8")
    session = root / "offline.tape"
    chosen = run(tools / ("tessel-fast" + suffix), sample, "--catalog", "catalog", catalog,
                 "--go", "Library", "--key", "Find", "--compose", "lin", "--type", "林", "--key", "Down",
                 "--key", "Enter", "--resize", "850", "570", "--record", session, "--svg", stdout=subprocess.PIPE)
    assert "林地".encode() in chosen.stdout and "山谷".encode() not in chosen.stdout
    catalog.unlink()
    offline = run(tools / ("tessel-fast" + suffix), sample, "--replay", session, "--svg", stdout=subprocess.PIPE)
    assert offline.stdout == chosen.stdout
    pick(tools / "flow_cpp")
    run(tools / ("search_list" + suffix), "--verify")
    if c23 == "1":
        pick(tools / "flow_c23")

    # Match the producer's generator, toolchain and standard library ABI, including debug iterators.
    cache = {}
    for line in (build / "CMakeCache.txt").read_text(encoding="utf-8").splitlines():
        key, sep, value = line.partition("=")
        if sep and key.startswith("CMAKE_"):
            cache[key.split(":")[0]] = value
    setup = ["-G", cache["CMAKE_GENERATOR"], "-DCMAKE_PREFIX_PATH=" + prefix.as_posix()]
    if libdir not in ("lib", "lib64"):
        setup.append("-DCocktailTessel_DIR=" + package.as_posix())
    for option, key in [("-A", "CMAKE_GENERATOR_PLATFORM"), ("-T", "CMAKE_GENERATOR_TOOLSET")]:
        if cache.get(key):
            setup.extend([option, cache[key]])
    for key in ("CMAKE_BUILD_TYPE", "CMAKE_MAKE_PROGRAM", "CMAKE_TOOLCHAIN_FILE", "CMAKE_EXE_LINKER_FLAGS"):
        if cache.get(key):
            setup.append(f"-D{key}={cache[key]}")
    source = root / "consumer"
    source.mkdir()
    shutil.copy(repo / "tests/consumer/CMakeLists.txt", source)
    shutil.copy(repo / "tests/consumer/fast.cpp", source)
    for name in ("flow.cpp", "flow.c", "search_list.cpp", "lemon_manager.cpp", "lemon_catalog.hpp"):
        shutil.copy(repo / "examples" / name, source)
    for lang in (["CXX", "C"] if c23 == "1" else ["CXX"]):
        dest = root / lang
        flags = []
        for key in (f"CMAKE_{lang}_COMPILER", f"CMAKE_{lang}_FLAGS"):
            if cache.get(key):
                flags.append(f"-D{key}={cache[key]}")
        run(cmake, "-S", source, "-B", dest, *setup, *flags, f"-DWITH_GUI={gui}",
            f"-DC_ONLY={int(lang == 'C')}")
        run(cmake, "--build", dest, *config_args)
        pick(dest / "bin" / "pick")
        if lang == "CXX":
            run(dest / "bin" / ("fast" + suffix))
            run(dest / "bin" / ("search" + suffix), "--verify")
            run(dest / "bin" / ("manager" + suffix), "--inspect", stdout=subprocess.PIPE)

    if cargo and not cargo.endswith("-NOTFOUND"):
        files = run(cargo, "package", "--manifest-path", repo / "rust/Cargo.toml",
                    "--list", "--offline", "--locked", "--allow-dirty",
                    stdout=subprocess.PIPE).stdout.splitlines()
        assert {b"LICENSE", b"NOTICE"}.issubset(files), files
        hint = (crate / "tessel-libdir.txt").read_text(encoding="utf-8").strip()
        assert not Path(hint).is_absolute() and (crate / hint).samefile(lib)
        (root / "src").mkdir()
        shutil.copy(crate / "examples/flow.rs", root / "src/main.rs")
        (root / "Cargo.toml").write_text(
            '[package]\nname = "sdk-client"\nversion = "0.1.0"\nedition = "2024"\n'
            '[dependencies.cocktail-tessel]\n'
            f'path = "{crate.relative_to(root).as_posix()}"\n'
            f'default-features = {"true" if gui == "1" else "false"}\n', encoding="utf-8")
        run(cargo, "build", "--offline", "--target-dir", root / "target")
        if os.name != "nt":
            env["DYLD_LIBRARY_PATH" if sys.platform == "darwin" else "LD_LIBRARY_PATH"] = str(lib)
        pick(root / "target" / "debug" / "sdk-client")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(dir=sys.argv[2], prefix="consumer-") as work:
        verify(Path(work))
