"""Check visible changes on one deterministic, independent journey without reference images."""
from pathlib import Path
import json
import struct
import subprocess
import sys
import tempfile


def require(value, message):
    if not value:
        raise AssertionError(message)


def verify(program, root):
    with tempfile.TemporaryDirectory(prefix="reht2-light-") as work:
        def render(setting, *extra):
            target = Path(work) / (setting + ("-touch" if extra else "") + ".bmp")
            result = json.loads(subprocess.check_output(
                [program, "--sets", root, "--set", "harbor", "--mute", "--capture", target,
                 "--ticks", "1100", "--screen", "2", "--clock-second", "0", "--sky", setting+"@1", *extra],
                cwd=work, timeout=60))
            require(result["weather"]["night"] and result["weather"]["lights"] ==
                    {"off": 0, "low": 1, "high": 2}[setting], "wrong light switch")
            image = target.read_bytes()
            offset, = struct.unpack_from("<I", image, 10)
            width, height, planes, depth = struct.unpack_from("<iiHH", image, 18)
            require(image[:2] == b"BM" and (planes, depth) == (1, 24) and width >= 800 and height >= 600,
                    "expected an SDL RGB capture")
            stride = (3*width+3) & ~3
            require(offset + stride*height <= len(image), "incomplete capture")
            # SDL may return a higher pixel density than the requested window.
            def region(x0, y0, x1, y1):
                return b"".join(image[p+3*(x0*width//800):p+3*(x1*width//800)]
                                for y in range(y0*height//600, y1*height//600)
                                for p in (offset+(height-1-y)*stride,))
            return (region(300, 230, 515, 340), region(0, 508, 230, 599),
                    region(10, 412, 340, 500), region(570, 255, 780, 580))

        off, low, high = (render(name) for name in ("off", "low", "high"))
        touch = render("off", "--touch")
        # No GPU-specific golden colours. Compare passes within one backend.
        def changed(a, b):
            return sum(x != y for x, y in zip(a, b))
        beam = changed(off[0], low[0]), changed(low[0], high[0])
        buttons = changed(off[2], touch[2]), changed(off[3], touch[3])
        require(min(beam) > 300, ("light missing from road", beam))
        require(min(buttons) > 3000, ("touch controls missing", buttons))
        require(off[1] == touch[1], "touch controls obscure speed or gear")
        print("Changed colour channels at tick 660, lights", beam, "controls", buttons)


if __name__ == "__main__":
    verify(Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve())
