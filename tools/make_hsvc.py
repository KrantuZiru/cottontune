"""Developer tool. Makes the outlines for HSVC voices in voice/: the word listener (SpIn v2), the pitch listener (RMVPE)
and the singer. The singer holds no voice: the app fills it with the numbers of the .pth file you load. Run once, with a
Python that has Applio's packages, from the folder of the HSVC trial:

    python tools/make_hsvc.py <trial's tools folder> <out folder> listen|pitch|sing
"""
import os, sys, warnings

TOOLS, OUT, WHAT = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2]), sys.argv[3]
warnings.filterwarnings("ignore")
sys.path.insert(0, TOOLS)
import hsvc_run                                     # noqa: F401  no internet, and the right folders; must come first
import numpy as np, onnx, torch, torch.nn as nn, torch.nn.functional as F
from onnx import TensorProto
from hsvc.hub import download_rmvpe, load_embedder
from hsvc.vc.model import HSVCConfig, HSVCGenerator
from hsvc.vc.predictors.rmvpe import RMVPE0Predictor

torch.set_num_threads(4)
os.makedirs(OUT, exist_ok=True)
os.chdir(OUT)
PAST, CHUNKS, AHEADS = dict(hsvc_words=200, hsvc_pitch=100), (8, 16, 32), (2, 4)     # 10 ms steps, as in src/voice/hsvc.cpp


def export(module, inputs, names, outputs, path):
    torch.onnx.export(module, tuple(inputs), path, opset_version=17, dynamo=False, do_constant_folding=True, input_names=names, output_names=outputs)
    return onnx.load(path)


def outside(t, where, offset=None):                 # keep the name and the size, leave the numbers out
    size = len(t.raw_data)
    t.ClearField("raw_data")
    t.data_location = TensorProto.EXTERNAL
    for k, v in [("location", where)] + ([("offset", offset)] if offset is not None else []) + [("length", size)]:
        e = t.external_data.add()
        e.key, e.value = k, str(v)


def with_shared_numbers(module, name, output):      # one outline per amount of sound, one file of numbers
    where, size = {}, 0
    with open(name + ".bin", "wb") as big:
        for steps in sorted({PAST[name] + c + a for c in CHUNKS for a in AHEADS}):
            path = f"{name}_{steps * 10}.onnx"
            m = export(module, [torch.randn(1, steps * 160) * 0.1], ["audio"], [output], path)
            for w in m.graph.initializer:
                if len(w.raw_data) < 4096:
                    continue
                key = hash(w.raw_data)
                if key not in where:
                    big.write(b"\0" * (-size % 4096))
                    size += -size % 4096
                    where[key] = size
                    big.write(w.raw_data)
                    size += len(w.raw_data)
                outside(w, name + ".bin", where[key])
            onnx.save(m, path)
            print(path, os.path.getsize(path) // 1024, "KB; shared numbers", size >> 20, "MB", flush=True)


class Words(nn.Module):
    def __init__(self):
        super().__init__()
        self.m = load_embedder("spin-v2").float().eval()
        self.m.config._attn_implementation = "eager"

    def forward(self, x):
        return self.m(x).last_hidden_state


class Pitch(nn.Module):                             # RMVPE from the sound itself; the Fourier transform is a convolution
    def __init__(self):
        super().__init__()
        r = RMVPE0Predictor(download_rmvpe(), device="cpu")
        self.net = r.model.float().eval()
        n, k = np.arange(1024), np.arange(513)[:, None]
        w = 0.5 - 0.5 * np.cos(2 * np.pi * n / 1024)
        waves = np.concatenate([np.cos(2 * np.pi * k * n / 1024) * w, np.sin(2 * np.pi * k * n / 1024) * w])
        self.register_buffer("waves", torch.from_numpy(waves.astype("f4"))[:, None])
        self.register_buffer("mel", r.mel_extractor.mel_basis.clone())

    def forward(self, x):
        y = F.conv1d(F.pad(x[:, None], (512, 512), mode="reflect"), self.waves, stride=160)
        m = torch.log(torch.clamp(torch.matmul(self.mel, torch.sqrt(y[:, :513] ** 2 + y[:, 513:] ** 2 + 1e-14)), min=1e-5))
        n = x.shape[1] // 160 + 1
        return self.net(F.pad(m, (0, -n % 32), mode="reflect"))[:, : n - 1]


class Singer(nn.Module):
    """The part of HSVC's streamer that learns. What comes before and after (the raw buzz and noise, their spectra, the
    filters) is plain arithmetic, which the app does itself. All memory between chunks goes in and out as s0, s1, ..."""

    def __init__(self, net):
        super().__init__()
        self.n = net
        half = torch.eye(128)[None]                 # 128 to 256 bands, as F.interpolate does it
        self.register_buffer("wider", F.interpolate(half, size=256, mode="linear", align_corners=False)[0])

    def memory(self):                               # sizes
        n = self.n
        return ([(1, 384, b.pad_left + b.pad_right) for b in n.enc_blocks] + [(1, 384, 1)]
                + [(1, 384, b.pad_left + b.pad_right) for b in n.dec_1d_blocks] + [(1, 5, 128, 2)]
                + [(1, 64, 128, b.pad_t_left + b.pad_t_right) for b in n.spec_2d_blocks] + [(1, 15, 256, 1)])

    def forward(self, content, prosody, source, speaker, protos, *s):
        n, s, new = self.n, list(s), []

        def follow(x):                              # what was remembered, then the new
            c = torch.cat((s.pop(0), x), dim=-1)
            return c

        def keep(c, k):
            new.append(c[..., -k:])

        def conv1d(b, x):
            t = x.shape[-1]
            c = follow(x)
            keep(c, b.pad_left + b.pad_right)
            h = b.norm(b.dwconv(c).transpose(1, 2))
            scale, shift = b.film(speaker)[:, None].chunk(2, dim=-1)
            p, q = b.pw1(h * (1 + scale) + shift).chunk(2, dim=-1)
            return c[:, :, b.pad_left : b.pad_left + t] + b.gamma * b.pw2(p * torch.sigmoid(p) * q).transpose(1, 2)

        def norm(m, x):                             # over the bands and an eighth of the channels, for each moment
            t = x.shape[-1]
            y = x.reshape(1, 8, 8 * 128, t)
            y = y - y.mean(dim=2, keepdim=True)
            y = (y / torch.sqrt((y * y).mean(dim=2, keepdim=True) + m.eps)).reshape(1, 64, 128, t)
            return y * m.weight[None, :, None, None] + m.bias[None, :, None, None]

        def conv2d(b, x):
            t = x.shape[-1]
            c = follow(x)
            keep(c, b.pad_t_left + b.pad_t_right)
            h = norm(b.norm, F.conv2d(c, b.dw.weight, b.dw.bias, padding=(b.pad_f, 0), groups=64))
            scale, shift = b.film(speaker)[:, :, None, None].chunk(2, dim=1)
            p, q = b.pw1(h * (1 + scale) + shift).chunk(2, dim=1)
            return c[:, :, :, b.pad_t_left : b.pad_t_left + t] + b.gamma * b.pw2(p * torch.sigmoid(p) * q)

        t = content.shape[1]
        base = n.in_norm(n.content_up(n.content_down(n.content_norm(content))) + n.prosody_proj(prosody))
        b = n.timbre_bank
        q = b.q_proj(base).view(1, t, 4, 64).transpose(1, 2)
        k = b.proto_keys.view(1, 16, 4, 64).permute(0, 2, 3, 1)
        v = protos.view(1, 16, 4, 64).transpose(1, 2)
        local = torch.matmul(torch.softmax(torch.matmul(q, k) * 0.125, dim=-1), v).transpose(1, 2).reshape(1, t, 256)
        h = (base + b.out_proj(local)).transpose(1, 2)
        for block in n.enc_blocks:
            h = conv1d(block, h)
        c = follow(h)
        keep(c, 1)
        a, z = c[..., :-1], c[..., 1:]
        h = torch.stack((0.75 * a + 0.25 * z, 0.25 * a + 0.75 * z), dim=-1).reshape(1, 384, 2 * t)
        for block in n.dec_1d_blocks:
            h = conv1d(block, h)
        c = follow(torch.cat((source, n.freq_coords.expand(1, 2, 128, 2 * t)), dim=1))
        keep(c, 2)
        f = n.latent_to_2d(h).view(1, 64, 128, 2 * t) + F.conv2d(c, n.src_to_2d.weight, n.src_to_2d.bias, padding=(1, 0))
        for block in n.spec_2d_blocks:
            f = conv2d(block, f)
        c = follow(n.head_1d(h).view(1, 15, 256, 2 * t))
        keep(c, 1)
        y = c[..., :-1] + torch.matmul(self.wider.T, n.head_2d(f))
        return (y[:, :13], *new)


def build(c):                                       # the same text as VoiceFile::build
    return " ".join(f"{k}={float(c[k]):g}" for k in sorted(c) if k not in ("embedder_model", "num_speakers"))


def make_singer():
    torch.manual_seed(0)
    net = HSVCGenerator(HSVCConfig()).float().eval()
    for p in net.parameters():
        p.requires_grad_(False)
        p.copy_(torch.randn_like(p) * 0.01)         # all different, so that none are merged
    singer, known, listed = Singer(net).eval(), dict(net.named_parameters()), None
    for steps in CHUNKS:
        memory = singer.memory()
        a = [torch.randn(1, steps, 768), torch.randn(1, steps, 19), torch.randn(1, 3, 128, 2 * steps), torch.randn(1, 256), torch.randn(1, 16, 256)]
        path = f"hsvc_sing_{steps * 10}.onnx"
        m = torch.onnx.export(singer, tuple(a + [torch.zeros(s) for s in memory]), path, opset_version=17, dynamo=False, do_constant_folding=False,
                              input_names=["content", "prosody", "source", "speaker", "protos"] + [f"s{i}" for i in range(len(memory))],
                              output_names=["filters"] + [f"n{i}" for i in range(len(memory))])
        m = onnx.load(path)
        lines = [build(HSVCConfig().to_dict())]
        for w in m.graph.initializer:
            if w.name.startswith("n.") and w.name[2:] in known:
                assert tuple(w.dims) == tuple(known[w.name[2:]].shape), w.name
                lines.append(w.name + " " + ",".join(map(str, w.dims)))
                outside(w, "voice")
            else:
                assert np.prod(w.dims) <= 128 * 256, w.name
        left = [k for k in known if k not in {l.split()[0][2:] for l in lines[1:]} and k not in ("timbre_bank.global_emb.weight", "timbre_bank.proto_values.weight")]
        assert not left, left
        assert listed in (None, sorted(lines[1:]))
        listed = sorted(lines[1:])
        onnx.save(m, path)
        print(path, os.path.getsize(path) // 1024, "KB", len(lines) - 1, "weights; memory", sum(int(np.prod(s)) for s in memory), flush=True)
    with open("hsvc_sing.txt", "w", newline="\n") as f:
        f.write("\n".join(lines) + "\n")


if __name__ == "__main__":
    dict(listen=lambda: with_shared_numbers(Words(), "hsvc_words", "content"), pitch=lambda: with_shared_numbers(Pitch(), "hsvc_pitch", "salience"), sing=make_singer)[WHAT]()
