"""Descarga el modelo Dettato (KobiMusic, Apache-2.0, 74 MB) y revisa que sea exactamente el esperado.
Uso: python fetch_dettato.py CARPETA"""
import hashlib, os, sys, urllib.request

NAME = "dettato-f16.gguf"
URL = "https://huggingface.co/kobimusic/dettato-gguf/resolve/73f622a5173c8c9112d7cf2081a0402d73746fc7/" + NAME
SHA256 = "73f08bfcad22c401c1e584229f2b49cb8097a9b539cc81fd29dca573d7585480"


def main():
    out = os.path.join(sys.argv[1], NAME)
    os.makedirs(sys.argv[1], exist_ok=True)
    digest = hashlib.sha256()
    with urllib.request.urlopen(URL) as r, open(out + ".parte", "wb") as f:
        while block := r.read(1 << 20):
            digest.update(block)
            f.write(block)
    if digest.hexdigest() != SHA256:
        os.remove(out + ".parte")
        sys.exit("El modelo descargado no es el esperado: " + digest.hexdigest())
    os.replace(out + ".parte", out)
    print("ok", out)


if __name__ == "__main__":
    main()
