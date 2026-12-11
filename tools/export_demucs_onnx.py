"""Exporta el nucleo de HTDemucs (Meta, licencia MIT) a ONNX para MonoBoy-Lab.
La STFT/iSTFT se hace en C++ (SongAnalyzer), aqui solo va la red.
Entradas : mix [1,2,L]  (L = 343980 = 7.8 s a 44.1 kHz)
           mag [1,4,2048,336] (STFT compleja como canales: Lre, Lim, Rre, Rim)
Salidas  : spec [1,16,2048,336] (4 fuentes x 4 canales, mismo formato)
           wave [1,4,2,L]
Fuentes  : drums, bass, other, vocals
Uso: python export_demucs_onnx.py salida.onnx [htdemucs|htdemucs_ft]"""
import sys, math, torch
from demucs.pretrained import get_model

class Core(torch.nn.Module):
    def __init__(self, m):
        super().__init__(); self.m = m
    def forward(self, mix, mag):
        m = self.m
        x = mag
        B, C, Fq, T = x.shape
        mean = x.mean(dim=(1, 2, 3), keepdim=True)
        std = x.std(dim=(1, 2, 3), keepdim=True)
        x = (x - mean) / (1e-5 + std)
        xt = mix
        meant = xt.mean(dim=(1, 2), keepdim=True)
        stdt = xt.std(dim=(1, 2), keepdim=True)
        xt = (xt - meant) / (1e-5 + stdt)
        saved, saved_t, lengths, lengths_t = [], [], [], []
        for idx, encode in enumerate(m.encoder):
            lengths.append(x.shape[-1])
            inject = None
            if idx < len(m.tencoder):
                lengths_t.append(xt.shape[-1])
                tenc = m.tencoder[idx]
                xt = tenc(xt)
                if not tenc.empty: saved_t.append(xt)
                else: inject = xt
            x = encode(x, inject)
            if idx == 0 and m.freq_emb is not None:
                frs = torch.arange(x.shape[-2], device=x.device)
                emb = m.freq_emb(frs).t()[None, :, :, None].expand_as(x)
                x = x + m.freq_emb_scale * emb
            saved.append(x)
        if m.crosstransformer:
            if m.bottom_channels:
                b, c, f, t = x.shape
                x = x.reshape(b, c, f * t)
                x = m.channel_upsampler(x)
                x = x.reshape(b, -1, f, t)
                xt = m.channel_upsampler_t(xt)
            x, xt = m.crosstransformer(x, xt)
            if m.bottom_channels:
                b, c, f, t = x.shape
                x = x.reshape(b, c, f * t)
                x = m.channel_downsampler(x)
                x = x.reshape(b, -1, f, t)
                xt = m.channel_downsampler_t(xt)
        for idx, decode in enumerate(m.decoder):
            skip = saved.pop(-1)
            x, pre = decode(x, skip, lengths.pop(-1))
            offset = m.depth - len(m.tdecoder)
            if idx >= offset:
                tdec = m.tdecoder[idx - offset]
                length_t = lengths_t.pop(-1)
                if tdec.empty:
                    pre = pre[:, :, 0]
                    xt, _ = tdec(pre, None, length_t)
                else:
                    skip = saved_t.pop(-1)
                    xt, _ = tdec(xt, skip, length_t)
        S = len(m.sources)
        x = x.view(B, S, -1, Fq, T)
        x = x * std[:, None] + mean[:, None]
        xt = xt.view(B, S, -1, mix.shape[-1])
        xt = xt * stdt[:, None] + meant[:, None]
        return x.reshape(B, S * 4, Fq, T), xt

def main():
    torch.backends.mha.set_fastpath_enabled(False)
    out = sys.argv[1]
    name = sys.argv[2] if len(sys.argv) > 2 else "htdemucs"
    bag = get_model(name)
    nets = bag.models
    if name == "htdemucs_ft":
        nets = [nets[3]]  # el especialista en voz
    net = nets[0].eval()
    L = int(net.segment * net.samplerate)
    T = math.ceil(L / net.hop_length)
    core = Core(net).eval()
    mix = torch.randn(1, 2, L) * 0.1
    z = net._spec(mix)
    mag = net._magnitude(z)
    assert mag.shape == (1, 4, 2048, T), mag.shape
    with torch.no_grad():
        torch.onnx.export(core, (mix, mag), out, input_names=["mix", "mag"],
                          output_names=["spec", "wave"], opset_version=17, dynamo=False)
    print("ok", out, L, T, net.sources)

if __name__ == "__main__":
    main()
