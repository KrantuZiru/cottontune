"""Developer tool. Writes down how hsvc_words.bin and hsvc_pitch.bin follow from the two public files they were made from, so
that the app can make them on any PC (src/voice/hsvc_parts.cpp). Run after make_hsvc.py, with the same Python:

    python tools/make_hsvc_recipe.py <pytorch_model.bin of SpIn v2> <rmvpe.pt> <voice folder>

Each line is "<how> <byte offset> <name> ...":
    copy  a tensor as it is                          flip  with its rows and columns swapped
    rows  some rows of one (from, to)
    norm  a weight kept as length and direction      fuse  a convolution, with the normalisation after it worked in
    here  numbers from <part>_start.bin (from, bytes), for what isn't in the public file
"""
import glob, os, sys
import numpy as np, onnx, torch

WORDS, PITCH, VOICE = sys.argv[1:4]


def numbers(path):
    d = torch.load(path, map_location="cpu", weights_only=True)
    return {k: v.float().numpy() for k, v in d.items() if v.is_floating_point()}


def layout(name):                                   # offset: (dims, numbers), over all outlines
    raw, r = np.memmap(f"{VOICE}/{name}.bin", mode="r", dtype="u1"), {}
    for p in sorted(glob.glob(f"{VOICE}/{name}_*.onnx")):
        for t in onnx.load(p, load_external_data=False).graph.initializer:
            e = {x.key: x.value for x in t.external_data}
            if e:
                o, n = int(e["offset"]), int(e["length"])
                r[o] = (tuple(t.dims), raw[o : o + n].view("<f4" if t.data_type == 1 else "u1"), t.name)
    return r, len(raw)


def close(a, b):
    return a.size == b.size and np.abs(a.ravel() - b.ravel()).max() <= 5e-6 * max(1e-3, np.abs(b).max())


def candidates(d):                                  # everything the arithmetic below can make
    for k, v in d.items():
        yield f"copy {{}} {k}", v
        if v.ndim == 2:
            yield f"flip {{}} {k}", v.T
        if k.endswith("weight.original0"):
            w = d[k[:-1] + "1"]
            yield f"norm {{}} {k} {k[:-1]}1", v * w / np.sqrt((w.astype("f8") ** 2).sum((0, 1), keepdims=True))
        if v.ndim == 4 and "." in k[:-7]:
            stem, last = k[: -len(".weight")].rsplit(".", 1)
            for n in [f"{stem}.{int(last) + 1}"] if last.isdigit() else []:
                if n + ".running_var" in d and d[n + ".weight"].size == v.shape[0]:
                    s = d[n + ".weight"] / np.sqrt(d[n + ".running_var"].astype("f8") + 1e-5)
                    yield f"fuse {{}} {k} {n}", v * s[:, None, None, None]
        if "gru" in k and not k.endswith("_reverse"):    # three gates in another order, both directions
            yield from gru(k, d)


def gru(k, d):
    kind, layer = k.rsplit(".", 1)[1].rsplit("_", 1)
    stem, n, order = k.rsplit(".", 1)[0], d[k].shape[0] // 3, (1, 0, 2)
    lines, parts = [], []
    kinds = ("bias_ih", "bias_hh") if kind.startswith("bias") else (kind,)
    for way in ("", "_reverse"):
        for which in kinds:
            name = f"{stem}.{which}_{layer}{way}"
            for g in order:
                lines.append((name, g * n, g * n + n))
                parts.append(d[name][g * n : g * n + n])
    yield lines, np.concatenate([p.ravel() for p in parts])


for source, name in ((WORDS, "hsvc_words"), (PITCH, "hsvc_pitch")):
    d, (want, size) = numbers(source), layout(name)
    made, lines, start, worst = list(candidates(d)), [f"size {size}"], b"", 0
    for o, (dims, x, label) in sorted(want.items()):
        for how, y in made:
            if x.dtype != np.dtype("<f4") or not close(np.asarray(y), x):
                continue
            worst = max(worst, float(np.abs(np.asarray(y).ravel() - x).max()))
            if isinstance(how, str):
                lines.append(how.format(o))
            else:
                for k, a, b in how:
                    lines.append(f"rows {o} {k} {a} {b}")
                    o += (b - a) * int(np.prod(d[k].shape[1:], dtype=int)) * 4
            break
        else:
            print("from here:", label, dims)
            lines.append(f"here {o} {len(start)} {x.nbytes}")
            start += x.tobytes()
    with open(f"{VOICE}/{name}_recipe.txt", "w", newline="\n") as f:
        f.write("\n".join(lines) + "\n")
    with open(f"{VOICE}/{name}_start.bin", "wb") as f:
        f.write(start)
    print(name, len(want), "pieces;", len(start), "bytes from here; furthest off", worst, {k: sum(l.startswith(k) for l in lines) for k in ("copy", "flip", "rows", "norm", "fuse", "here")})
