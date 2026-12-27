"""Developer tool. Makes the model outlines in voice/, which hold no voice: the app fills them with the numbers of
the .pth file you load. Run once, with a Python that has Applio's packages:

    python tools/make_templates.py <applio code folder> <contentvec folder> <out folder> hubert|v1|v2
    python tools/make_templates.py <applio code folder> <contentvec folder> <out folder> reference <16 kHz floats> [voice.pth]

"reference" writes PyTorch's own answers for tests/test_voice_model.cpp.
"""
import math, os, sys, warnings

CODE, CONTENTVEC, OUT, WHAT = sys.argv[1], *(os.path.abspath(p) for p in sys.argv[2:4]), sys.argv[4]
REST = [os.path.abspath(p) for p in sys.argv[5:]]
warnings.filterwarnings("ignore")
os.environ["HF_HUB_OFFLINE"] = "1"
sys.path.insert(0, CODE)
os.makedirs(OUT, exist_ok=True)
os.chdir(OUT)
import numpy as np, onnx, torch
import torch.nn.utils.parametrize as P
from onnx import TensorProto
from rvc.lib.algorithm import onnx as applio_onnx
from rvc.lib.algorithm.synthesizers import Synthesizer
from transformers import HubertModel

torch.set_num_threads(4)
CHUNKS, PAST, EXTRA = (8, 16, 32), 100, 4          # in 10 ms steps: 1 s of past, and 40 ms more than needed for joining
RATES = {                                           # how each kind of voice grows 100 steps a second into sound
    1: {32000: ([10, 4, 2, 2, 2], [16, 16, 4, 4, 4]), 40000: ([10, 10, 2, 2], [16, 16, 4, 4]), 48000: ([10, 6, 2, 2, 2], [16, 16, 4, 4, 4])},
    2: {24000: ([10, 6, 2, 2], [20, 12, 4, 4]), 32000: ([10, 8, 2, 2], [20, 16, 4, 4]), 40000: ([10, 10, 2, 2], [16, 16, 4, 4]), 48000: ([12, 10, 2, 2], [24, 20, 4, 4])},
}


def config(version, rate, speakers=1):
    ups, kernels = RATES[version][rate]
    return [1025, 32, 192, 192, 768, 2, 6, 3, 0, "1", [3, 7, 11], [[1, 3, 5]] * 3, ups, 512, kernels, speakers, 256, rate]


def build(c):                                       # the same text as VoiceFile::build
    w = lambda v: "[" + ",".join(map(w, v)) + "]" if isinstance(v, list) else str(v)
    return " ".join(w(v) for i, v in enumerate(c) if i > 1 and i not in (8, 15))


class Hiss:                                         # the model makes its own noise; here it is handed in, so answers can be compared
    now = None


torch.randn_like, _randn_like = (lambda x: Hiss.now if Hiss.now is not None and x.shape == Hiss.now.shape else _randn_like(x)), torch.randn_like
torch.rand, _rand = (lambda *s, **k: torch.zeros(*s) if Hiss.now is not None else _rand(*s, **k)), torch.rand


def network(c, version, f0):
    return Synthesizer(*c, use_f0=f0, text_enc_hidden_dim=256 if version == 1 else 768, vocoder="HiFi-GAN").float().eval()


def plain_weights(net):
    for m in net.modules():
        if P.is_parametrized(m, "weight"):
            P.remove_parametrizations(m, "weight", leave_parametrized=True)
    for p in net.parameters():
        p.requires_grad_(False)
    return net


class Singer(torch.nn.Module):
    def __init__(self, net, head, f0):
        super().__init__()
        self.n, self.head, self.f0 = net, head, f0

    def forward(self, phone, noise, g, pitch=None, pitchf=None, hiss=None):
        Hiss.now = hiss
        n, t = self.n, phone.shape[1]
        m, logs, mask = n.enc_p(phone * 1.0, pitch, torch.tensor([t]))
        z = (m + torch.exp(logs) * noise * 0.66666) * mask
        z, mask = z[:, :, self.head :], mask[:, :, self.head :]
        z = n.flow(z, mask, g=g, reverse=True) * mask
        y = n.dec(z, pitchf[:, self.head :], g=g) if self.f0 else n.dec(z, g=g)
        Hiss.now = None
        return y[0, 0]


def singer_inputs(t, version, rate, f0):
    a = [torch.randn(1, t, 256 if version == 1 else 768), torch.randn(1, 192, t), torch.randn(1, 256, 1)]
    return a + ([torch.full((1, t), 80), torch.full((1, t), 200.0), None] if f0 else [])


def export(module, inputs, names, output, path):
    torch.onnx.export(module, tuple(inputs), path, opset_version=17, dynamo=False, do_constant_folding=False, input_names=names, output_names=[output])
    return onnx.load(path)


def outside(t, where, offset=None):                 # keep the name and the size, leave the numbers out
    size = len(t.raw_data)
    t.ClearField("raw_data")
    t.data_location = TensorProto.EXTERNAL
    for k, v in [("location", where)] + ([("offset", offset)] if offset is not None else []) + [("length", size)]:
        e = t.external_data.add()
        e.key, e.value = k, str(v)


def make_singers(version):
    for rate in RATES[version]:
        for f0 in (True, False):
            c = config(version, rate)
            net = plain_weights(network(c, version, f0))
            enc = applio_onnx.Encoder(c[3], c[4], c[5], c[6], c[7], float(c[8])).float().eval()
            enc.load_state_dict(net.enc_p.encoder.state_dict())
            net.enc_p.encoder = enc
            for p in net.parameters():
                p.requires_grad_(False)
                p.copy_(torch.randn_like(p) * 0.01)    # all different, so that none are merged
            name, known = f"v{version}_{rate}_{'pitch' if f0 else 'plain'}", dict(net.named_parameters())
            listed = None
            for chunk in CHUNKS:
                t, keep = PAST + chunk, chunk + EXTRA
                a = singer_inputs(t, version, rate, f0)
                if f0:
                    a[5] = torch.randn(1, keep * rate // 100, 1)
                path = f"{name}_{chunk * 10}.onnx"
                m = export(Singer(net, t - keep, f0), a, ["phone", "noise", "speaker"] + ["pitch", "pitchf", "hiss"] * f0, "audio", path)
                lines = [build(c)]
                for w in m.graph.initializer:
                    if w.name.startswith("n.") and w.name[2:] in known:
                        assert tuple(w.dims) == tuple(known[w.name[2:]].shape), w.name
                        lines.append(w.name + " " + ",".join(map(str, w.dims)))
                        outside(w, "voice")
                    else:
                        assert np.prod(w.dims) < 5000, w.name
                used = {l.split()[0][2:] for l in lines[1:]}
                left = [k for k in known if k not in used and not k.startswith(("enc_q.", "emb_g."))]
                assert not left, left
                assert listed in (None, sorted(lines[1:]))
                listed = sorted(lines[1:])
                onnx.save(m, path)
                print(path, os.path.getsize(path) // 1024, "KB", len(lines) - 1, "weights", flush=True)
            with open(name + ".txt", "w", newline="\n") as f:
                f.write("\n".join(lines) + "\n")


def listener(version):
    class WithProjection(HubertModel):
        def __init__(self, c):
            super().__init__(c)
            self.final_proj = torch.nn.Linear(c.hidden_size, c.classifier_proj_size)

    hub = WithProjection.from_pretrained(CONTENTVEC, local_files_only=True, attn_implementation="eager").float().eval()
    for p in hub.parameters():
        p.requires_grad_(False)

    class Listener(torch.nn.Module):
        def __init__(self):
            super().__init__()
            self.m = hub

        def forward(self, x):                       # version 1 voices were trained on the ninth layer, projected
            if version == 2:
                return self.m(x).last_hidden_state
            return self.m.final_proj(self.m(x, output_hidden_states=True).hidden_states[9])

    return Listener()


def make_listeners():
    where, size = {}, 0
    with open("contentvec.bin", "wb") as big:       # all outlines share one file of numbers
        for version in (2, 1):
            net = listener(version)
            for chunk in CHUNKS:
                path = f"listen_v{version}_{chunk * 10}.onnx"
                m = export(net, [torch.randn(1, (PAST + chunk) * 160 + 80)], ["audio"], "phone", path)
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
                    outside(w, "contentvec.bin", where[key])
                onnx.save(m, path)
                print(path, os.path.getsize(path) // 1024, "KB; shared numbers", size >> 20, "MB", flush=True)


def reference(voice):
    a16 = np.fromfile(REST[0], "f4")
    torch.manual_seed(1)
    kinds = [("v1_32000_pitch", 1, 32000, True, 8, None), ("v2_48000_plain", 2, 48000, False, 16, None)]
    if voice:
        kinds.insert(0, ("own", 2, 40000, True, 8, voice))
    for name, version, rate, f0, chunk, path in kinds:
        if path:
            d = torch.load(path, map_location="cpu", weights_only=True)
            assert (d["version"], d["config"][-1]) == ("v2", rate)
        else:
            c = config(version, rate, 2)
            net = network(c, version, f0)
            d = dict(weight={k: v.half() for k, v in net.state_dict().items() if not k.startswith("enc_q.")}, config=c, version=f"v{version}", f0=int(f0), sr=f"{rate // 1000}k")
            torch.save(d, name + ".pth")
        net = network([*d["config"][:15], len(d["weight"]["emb_g.weight"]), *d["config"][16:]], version, f0)
        r = net.load_state_dict(d["weight"], strict=False)
        assert not r.unexpected_keys and all(k.startswith("enc_q.") for k in r.missing_keys)
        plain_weights(net)
        t, keep = PAST + chunk, chunk + EXTRA
        audio = torch.from_numpy(a16[32000 : 32000 + t * 160].copy())
        hz = 200 + 30 * torch.sin(torch.arange(t) / 9.0)
        hz[20:30] = 0
        mel = lambda x: 1127 * torch.log1p(torch.as_tensor(x) / 700)
        coarse = torch.where(hz > 0, (mel(hz) - mel(50.0)) * 254 / (mel(1100.0) - mel(50.0)) + 1, torch.ones(t)).clamp(1, 255).round().long()
        noise, hiss = torch.randn(1, 192, t), torch.randn(1, keep * rate // 100, 1)
        with torch.no_grad():
            phone = listener(version)(torch.nn.functional.pad(audio, (0, 80))[None]).repeat_interleave(2, 1)[:, :t]
            g = net.emb_g(torch.zeros(1, dtype=torch.long)).unsqueeze(-1)
            y = Singer(net, t - keep, f0)(phone, noise, g, *([coarse[None], hz[None], hiss] if f0 else []))
        for part, v in dict(audio=audio, hz=hz, noise=noise, hiss=hiss, sound=y).items():
            v.numpy().astype("f4").tofile(f"{name}.{part}")
        print(name, "sound", tuple(y.shape), "level %.4f" % y.std())


dict(hubert=make_listeners, v1=lambda: make_singers(1), v2=lambda: make_singers(2), reference=lambda: reference(REST[1] if len(REST) > 1 else None))[WHAT]()
