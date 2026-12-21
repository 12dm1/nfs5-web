"""Build out/addon_cars (the server's --addons layer, docs/tasks/SITE1-public-site.md "EA add-on cars") from EA's four
official add-on car packages: each package's files placed where its move.txt installs them, bytes unchanged.

    python tools/make_addon_layer.py <folder with 928gts.exe, 9592.zip, gt3install.exe and the GT2 zip> [out/addon_cars]

The roster FEData/Data/nfs5.car comes from the 928 package only (EA's last: 959/GT2/GT3 enabled + the 928 record). The GT2
package has no move.txt: its files go to GameData/CarModel. The packages are self-extracting ZIPs: read as ZIPs, never run.
"""
import os
import sys
import zipfile

PACKAGES = (('928gts.exe', ''), ('9592.zip', 'DL_959/'), ('gt3install.exe', ''))
GT2 = '1387365536-97-911-GT2-Race-Version.zip'


def main():
    src = sys.argv[1]
    out = sys.argv[2] if len(sys.argv) > 2 else os.path.join(os.path.dirname(__file__), '..', 'out', 'addon_cars')
    if os.path.exists(out):
        sys.exit(f'{out} exists: remove it first')

    def put(rel, data):
        p = os.path.join(out, rel)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, 'wb') as f:
            f.write(data)
        print(rel, len(data))

    for pkg, pre in PACKAGES:
        z = zipfile.ZipFile(os.path.join(src, pkg))
        for line in z.read(pre + 'move.txt').decode('latin1').splitlines():
            if ',' not in line:
                continue
            name, dest = line.split(',', 1)
            dest = dest.strip().replace('\\', '/')
            if name.lower() == 'nfs5.car' and pkg != '928gts.exe':
                continue
            if dest.lower().startswith('fedata/'):
                dest = 'FEData/' + dest[7:]
            real = [i.filename for i in z.infolist() if i.filename.lower() == (pre + name).lower()][0]
            put(os.path.dirname(dest) + '/' + real[len(pre):], z.read(real))
    z = zipfile.ZipFile(os.path.join(src, GT2))
    for i in z.infolist():
        put('GameData/CarModel/' + i.filename, z.read(i.filename))


if __name__ == '__main__':
    main()
