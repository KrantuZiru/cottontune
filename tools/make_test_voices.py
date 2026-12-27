"""Makes the tiny files in tests/data with real PyTorch. Run once: python tools/make_test_voices.py tests/data"""
import collections, os, sys
import torch

out = sys.argv[1]
CONFIG = [1025, 32, 192, 192, 768, 2, 6, 3, 0, "1", [3, 7, 11], [[1, 3, 5]] * 3, [10, 10, 2, 2], 512, [16, 16, 4, 4], 109, 256, 40000]


def weights(kind):
    w = collections.OrderedDict()
    w["a.weight"] = (torch.arange(6).reshape(2, 3) * 0.25 - 0.5).to(kind)
    w["b.bias"] = torch.tensor([1.5, -2.0, 65504.0, 5.9604645e-08]).to(kind)       # the ends of half precision
    w["c.turned"] = torch.arange(6.0).reshape(2, 3).to(kind).t()                    # stored in another order
    w["emb_g.weight"] = torch.ones(3, 4).to(kind)
    return w


def save(name, d, **k):
    torch.save(d, os.path.join(out, name), **k)


v2 = dict(weight=weights(torch.half), config=CONFIG, epoch=200, sr=40000, f0=True, version="v2", embedder_model="contentvec", vocoder="HiFi-GAN")
save("v2.pth", v2)
save("v1.pth", dict(weight=weights(torch.float), config=CONFIG[:-1] + [32000], info="200epoch", sr="32k", f0=0, version="v1"))
save("old.pth", v2, _use_new_zipfile_serialization=False)
save("vocoder.pth", {**v2, "vocoder": "RefineGAN"})
save("embedder.pth", {**v2, "embedder_model": "japanese-hubert-base"})
save("training.pth", dict(model=weights(torch.float), iteration=5, optimizer={}, learning_rate=1e-4))


HSVC = dict(sample_rate=48000, hop_in=480, silence_thresh_db=-64.0, nyquist_ratio=0.99, use_spec_res=False, use_soft_limiter=True, num_speakers=768, embedder_model="spin-v2")
hsvc = dict(architecture="hsvc", version="v1", f0=1, sr="48k", vocoder="HSVC", embedder_model="spin-v2", speakers_id=1, config=HSVC, speaker_map={"sunny": 0},
            weight={**weights(torch.float), "timbre_bank.global_emb.weight": torch.ones(3, 4)}, feature_index=dict(format="int8_l2", vectors_int8=torch.ones(2, 3).to(torch.int8), dim=3), epoch=15)
save("hsvc.pth", hsvc)
save("hsvc_rate.pth", {**hsvc, "sr": "32k", "config": {**HSVC, "sample_rate": 32000}})
save("hsvc_embedder.pth", {**hsvc, "embedder_model": "contentvec", "config": {**HSVC, "embedder_model": "contentvec"}})


class Hostile:
    def __reduce__(self):
        return os.system, ("echo ran > hostile_ran.txt",)


save("hostile.pth", {**v2, "info": Hostile()})
save("hostile4.pth", {**v2, "info": Hostile()}, pickle_protocol=4)

# What hsvc_parts.cpp can do with a public file: tests/test_hsvc_parts.cpp knows what must come out
numbers = collections.OrderedDict(a=torch.arange(6.0).reshape(2, 3), b=torch.arange(4.0) + 10, n=torch.tensor(7))
numbers["w.g"], numbers["w.v"] = torch.tensor([[[10.0, 4.0]]]), torch.tensor([[[3.0, 2.0]], [[4.0, 0.0]]])
numbers["c.0.weight"] = torch.tensor([1.0, 2.0, 3.0, 4.0]).reshape(2, 1, 1, 2)
numbers["c.1.weight"], numbers["c.1.running_var"] = torch.tensor([2.0, 6.0]), torch.tensor([4.0, 9.0]) - 1e-5
save("numbers.pth", numbers)
