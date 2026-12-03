# Copies assets/badges/NN_name[_suffix].png (the source of truth) to tools/resources/badge_NN_name[_suffix].png,
# flat, so the mod can load them by a plain file name. Run from the repo root after the badges change:
#   python3 -I tools/badges/install_resources.py
import glob, os, shutil
os.makedirs('tools/resources', exist_ok=True)
for f in glob.glob('tools/resources/badge_*.png'): os.remove(f)
n = 0
for f in sorted(glob.glob('assets/badges/[0-9]*_*.png')):
    shutil.copyfile(f, 'tools/resources/badge_' + os.path.basename(f)); n += 1
print(n, 'badges installed')
