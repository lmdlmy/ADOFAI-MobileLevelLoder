"""Reassemble the 3.4.1 ARM64 samples and verify all four files."""
from pathlib import Path
import hashlib
import lzma
import tempfile

root = Path(__file__).resolve().parent

def digest(path):
    h = hashlib.sha256()
    with path.open('rb') as src:
        for block in iter(lambda: src.read(1024 * 1024), b''):
            h.update(block)
    return h.hexdigest()

def restore(name, expected):
    path = root / name
    if not path.exists():
        parts = sorted(root.glob(name + '.xz.[0-9][0-9]'))
        if not parts:
            raise FileNotFoundError(name)
        decoder = lzma.LZMADecompressor()
        with tempfile.NamedTemporaryFile(dir=root, delete=False) as out:
            temp = Path(out.name)
        try:
            with temp.open('wb') as out:
                for part in parts:
                    out.write(decoder.decompress(part.read_bytes()))
            if not decoder.eof or decoder.unused_data or digest(temp) != expected:
                raise ValueError('Incomplete or invalid parts: ' + name)
            temp.replace(path)
        finally:
            if temp.exists():
                temp.unlink()
    if digest(path) != expected:
        raise ValueError('SHA-256 mismatch, existing file left intact: ' + name)
    print(name, 'OK')

if __name__ == '__main__':
    for row in (root / 'SHA256SUMS').read_text().splitlines():
        sha, filename = row.split()
        restore(filename, sha)
