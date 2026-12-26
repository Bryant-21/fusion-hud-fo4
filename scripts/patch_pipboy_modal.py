"""Keep the Pip-Boy Assign Favorite dialog above the inventory item card.

Extract Interface/Fusion/PipboyTabs.swf from FusionHUD - Main.ba2.
Run with Python 3, Java and the full JPEXS FFDec 26.5.0 distribution:
    python scripts/patch_pipboy_modal.py PipboyTabs.swf fixed.swf /path/to/ffdec.jar

For 3.1.0 with condition bars, run patch_condition_bars.py first and use its output.
"""

import argparse
import hashlib
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory


# Method body 77 is FusionItemCardScroll.Update in these exact builds.
# Each input has its own expected output so unrelated SWF changes fail closed.
OUTPUTS = {
    # Fusion HUD 4.0.1
    "f007d649221e98937903e2459ed26f31a6f8d691a35a6637cb8750694d412659":
        "e4532b62b9c1c675e0bf133bf09f4c49e7e4807a7550312cc398f473fe14e8b8",
    # Fusion HUD 4.0.0
    "0b23fe239907ba7928bf1e85e1be1a3669f4617f472c50a7e5feca90b278c015":
        "98657cea27512e41ec99e854ab3dcc5ea06a71d4f6379c3fa972fdc068c682f0",
    # Fusion HUD 3.1.0
    "09366cd31cc37bcc8442d0783a24666537a9316e660b31b34ee181842c740007":
        "f09c77aa376667cc948269de38e55f149218419c1ab4d8bad2186e5b292bbf8e",
    # Fusion HUD 3.1.0 after scripts/patch_condition_bars.py
    "a70fa72564cd79f45bec8bad607241ac34bc6499d785a690239bc72bb63afa60":
        "4b804aa8f85117cef1f0e317c57c908b79f7aa527c8669e8630fb0c59d84341e",
}

# The vanilla assignment and quantity popups share a layer beneath the injected card.
MODAL = """
getlocal0
getproperty Multiname("_page",[PackageNamespace(""),PrivateNamespace("FusionItemCardScroll")])
iffalse modal_done
getlocal0
getproperty Multiname("_page",[PackageNamespace(""),PrivateNamespace("FusionItemCardScroll")])
getproperty QName(PackageNamespace(""),"ModalFadeRect_mc")
setlocal 6
getlocal 6
iffalse modal_done
getlocal 6
getproperty QName(PackageNamespace(""),"visible")
iffalse modal_done
getlocal 6
getproperty QName(PackageNamespace(""),"parent")
getlocal0
getproperty Multiname("_page",[PackageNamespace(""),PrivateNamespace("FusionItemCardScroll")])
strictequals
iffalse modal_done
getlocal0
getproperty Multiname("_page",[PackageNamespace(""),PrivateNamespace("FusionItemCardScroll")])
setlocal 7
getlocal 7
getlocal 6
getlocal 7
getproperty QName(PackageNamespace(""),"numChildren")
pushbyte 1
subtract
callpropvoid QName(PackageNamespace(""),"setChildIndex"), 2
modal_done:
"""


def patch(base, output, jar):
    if output.exists():
        raise FileExistsError(f"Output already exists: {output}")
    data = base.read_bytes()
    source_hash = hashlib.sha256(data).hexdigest()
    if source_hash in OUTPUTS.values():
        raise ValueError("PipboyTabs.swf already has the modal patch.")
    if source_hash not in OUTPUTS:
        raise ValueError(f"Unsupported PipboyTabs.swf SHA-256: {source_hash}. "
                         "Use Fusion HUD 4.0.1, 4.0.0 or 3.1.0, or 3.1.0 with patch_condition_bars.py.")

    java = ["java", "-Xmx256m", "-XX:ActiveProcessorCount=2", "-jar", str(jar)]
    cls = "FusionItemCardScroll"
    with TemporaryDirectory() as tmp:
        root = Path(tmp)
        (root / "source.swf").write_bytes(data)
        subprocess.run(java + ["-format", "script:pcode", "-selectclass", cls, "-export",
                               "script", "pc", "source.swf"], cwd=root, check=True, timeout=90)
        src = (root / "pc/scripts" / (cls + ".pcode")).read_text(encoding="utf-8-sig")
        trait = src.index('trait method QName(PackageNamespace(""),"Update")')
        start = src.index("method\n", trait)
        end = src.index("end ; method", start) + len("end ; method")
        code = "\n".join(line.strip() for line in src[start:end].splitlines())
        for old, new in (("localcount 6", "localcount 8"), ("maxstack 4", "maxstack 8"),
                         ("pushscope\n", "pushscope\n" + MODAL)):
            if code.count(old) != 1:
                raise ValueError(f"Unexpected Update body at {old!r}")
            code = code.replace(old, new)
        (root / "Update.pcode").write_text(code, encoding="utf-8")
        subprocess.run(java + ["-replace", "source.swf", "modal.swf", cls, "Update.pcode", "77"],
                       cwd=root, check=True, timeout=90)
        result = (root / "modal.swf").read_bytes()
        actual = hashlib.sha256(result).hexdigest()
        if actual != OUTPUTS[source_hash]:
            raise ValueError(f"Unexpected output SHA-256: {actual}. Check FFDec 26.5.0 and method 77.")
        with output.open("xb") as out:
            out.write(result)
        print(f"{actual}  {output}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("input", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("ffdec_jar", type=Path)
    args = parser.parse_args()
    try:
        patch(args.input, args.output, args.ffdec_jar.resolve())
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        parser.exit(1, f"Error: {error}\n")
