"""disc.py: reads the player's disc image."""
import os, struct


class BadDisc(Exception):
    pass


def extract(iso, out):
    """Copies the disc's files except the big SIREN.0xx ones, which the game reads from the image itself."""
    with open(iso, 'rb') as f:
        def sectors(at, size):
            f.seek(at * 2048)
            return f.read(size)

        def walk(at, size, path, depth=0):
            data, i = sectors(at, size), 0
            while i < len(data):
                length = data[i]
                if length == 0:  # records never cross a sector
                    i = (i // 2048 + 1) * 2048
                    continue
                record = data[i:i + length]
                i += length
                name = record[33:33 + record[32]]
                if name in (b'\0', b'\1'):
                    continue
                name = name.decode('ascii', 'replace').split(';')[0]
                if not name.replace('.', '').replace('_', '').isalnum():
                    raise BadDisc('Unexpected file name on the disc: %r' % name)
                start, = struct.unpack_from('<I', record, 2)
                bytes_, = struct.unpack_from('<I', record, 10)
                if record[25] & 2:
                    if depth < 8:
                        walk(start, bytes_, os.path.join(path, name), depth + 1)
                elif bytes_ < 50_000_000:
                    os.makedirs(path, exist_ok=True)
                    with open(os.path.join(path, name), 'wb') as target:
                        target.write(sectors(start, bytes_))

        volume = sectors(16, 2048)
        if volume[1:6] != b'CD001':
            raise BadDisc('This file is not a disc image (.iso).')
        walk(struct.unpack_from('<I', volume, 158)[0], struct.unpack_from('<I', volume, 166)[0], out)
    if not os.path.exists(os.path.join(out, 'SCES_519.20')):
        raise BadDisc('This is not the European Forbidden Siren (SCES-51920).')
