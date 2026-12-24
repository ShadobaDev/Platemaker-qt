#!/usr/bin/env python3
"""Package a Linux build three ways: an AppImage, a .deb and a .tar.gz, with their SHA-256 sums.

    make_linux.py BUILD_DIR

BUILD_DIR is a configured and built Release tree. The files land in installer-output/. All hold the program, Qt and
libplatemaker, and differ in where the other libraries come from:

- the .deb holds none and names their packages, which apt installs;
- the .tar.gz holds libvips and what it needs, and linux/install.sh, which says what is missing of the rest;
- the AppImage has nobody to say so: it also holds what not every desktop has (NOT_EVERY_DESKTOP below).

They are taken from the system this runs on, so build on the oldest Ubuntu to be supported: a package runs on that
release and on newer ones, not on older ones.

What every Linux desktop has stays the system's (SYSTEM below): the C and C++ runtime, the graphics drivers, X11 and
Wayland, the fonts, and GTK with its libraries, which must match the desktop's own. So does every library those load:
a newer glib that found this system's older libmount beside the program would not start.

Needs dpkg-dev, squashfs-tools and desktop-file-utils. The AppImage's runtime is downloaded, pinned by its sum.
"""
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / 'installer-output'

RUNTIME_URL = 'https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64'
RUNTIME_SHA256 = '2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d'

SYSTEM = re.compile(
    r'(ld-linux-x86-64|linux-vdso|lib(c|m|dl|rt|pthread|resolv|stdc\+\+|gcc_s'
    r'|GL|GLX|EGL|GLdispatch|drm|gbm|vulkan'
    r'|X11|X11-xcb|Xau|Xdmcp|Xext|xcb|xkbcommon(-x11)?|wayland-(client|cursor|egl)'
    r'|fontconfig|freetype|harfbuzz|expat|z|dbus-1|systemd'
    r'|glib-2|gio-2|gobject-2|gmodule-2|gthread-2'
    r'|gtk-3|gdk-3|gdk_pixbuf-2|pango.*|cairo.*|atk.*|epoxy))[-.0-9]*\.so(\.|$)')

# Debian has another libjpeg than Ubuntu, so this one is bundled although GTK's picture loader uses it too.
NOT_EVERYWHERE = {'libjpeg.so.8'}

# What Qt needs on X11, and a Wayland desktop may lack. The two halves of libxkbcommon share private structures, so
# both come from one place: the AppImage, or the system.
NOT_EVERY_DESKTOP = {'libxkbcommon.so.0', 'libxkbcommon-x11.so.0', 'libxcb-xkb.so.1'}

# Loaded only on a desktop that has GTK, so it brings none along and does not make the .deb require it.
GTK_PLUGIN = 'plugins/platformthemes/libqgtk3.so'

INSTALL_DIR = 'opt/platemaker'
FOLDER_MODE, PROGRAM_MODE, FILE_MODE = 0o755, 0o755, 0o644


def run(*command, **options):
    return subprocess.run([str(c) for c in command], check=True, text=True, stdout=subprocess.PIPE, **options).stdout


def cached(build, name):
    return re.search(rf'^{name}:\w+=(.*)$', (build / 'CMakeCache.txt').read_text(), re.M).group(1)


def binaries(tree):
    return [tree / 'bin/Platemaker'] + sorted(p for p in tree.rglob('*.so*') if p.is_file() and not p.is_symlink())


def needed(binary, tree):
    """The libraries `binary` loads, as {name: path}. One that is not found stops the packaging."""
    env = dict(os.environ, LD_LIBRARY_PATH=str(tree / 'lib'))
    found = {}
    for line in run('ldd', binary, env=env).splitlines():
        name, arrow, path = line.strip().partition(' => ')
        if arrow and path.startswith('not found'):
            sys.exit(f'{binary}: {name} not found')
        if arrow:
            found[name] = Path(path.rsplit(' (', 1)[0])
    return found


def bundle(tree, also=frozenset()):
    """Copy into the tree what it takes from this system and may not find on another, and the libraries named in `also`.

    Returns where the libraries came from: ({name: path} of the bundled, {name: path} of those left to the system).
    """
    found, optional = {}, {}
    for binary in binaries(tree):
        (optional if binary == tree / GTK_PLUGIN else found).update(needed(binary, tree))
    system = {name: path for name, path in (optional | found).items() if SYSTEM.match(name)}
    for path in list(system.values()):
        system |= needed(path, tree)
    for name in NOT_EVERYWHERE | also:
        system.pop(name, None)
    bundled = {name: path for name, path in found.items() if name not in system and tree not in path.parents}
    for name, path in bundled.items():
        shutil.copy(path.resolve(), tree / 'lib' / name)
        (tree / 'lib' / name).chmod(FILE_MODE)
        run('strip', '--strip-unneeded', tree / 'lib' / name)
    return bundled, system


def owner(path):
    """The distribution's package a file came from."""
    # dpkg knows a file by one of its two names, with /usr or, before the merge, without.
    real = str(path.resolve())
    for candidate in (real, real.removeprefix('/usr')):
        answer = subprocess.run(['dpkg', '-S', candidate], text=True, capture_output=True)
        if answer.returncode == 0:
            return answer.stdout.split(': ')[0]
    sys.exit(f'{path}: in no package')


def packages(files):
    """The packages the files came from: {name: (version, source, source version)}."""
    owners = {owner(path) for path in files}
    query = '${Package}\t${Version}\t${source:Package}\t${source:Version}\n'
    rows = (line.split('\t') for line in run('dpkg-query', '-W', '-f', query, *sorted(owners)).splitlines())
    return {name: rest for name, *rest in rows}


def write_notices(tree, bundled):
    """What each bundled package is, where its source is, and its copyright file; then the licences those name."""
    system = re.search(r'PRETTY_NAME="(.*)"', Path('/etc/os-release').read_text()).group(1)
    text = [f'The libraries below are bundled with Platemaker as {system} ships them, unchanged but for their debugging\n'
            'symbols. The source of each is at the address given with it.\n']
    named = set()
    for name, (version, source, source_version) in bundled.items():
        notice = Path(f'/usr/share/doc/{name}/copyright').read_text(errors='replace')
        named |= set(re.findall(r'/usr/share/common-licenses/([A-Za-z]+(?:-[0-9]+(?:\.[0-9]+)?)?)', notice))
        text.append(f'{"=" * 100}\n{name} {version}\n'
                    f'https://launchpad.net/ubuntu/+source/{source}/{source_version}\n{"=" * 100}\n\n{notice}')
    for licence in sorted(named):
        path = Path('/usr/share/common-licenses') / licence
        if path.is_file():
            text.append(f'{"=" * 100}\n/usr/share/common-licenses/{licence}\n{"=" * 100}\n\n{path.read_text(errors="replace")}')
    (tree / 'bin/credits/THIRD-PARTY-NOTICES.txt').write_text('\n'.join(text))


def add_to_sbom(tree, bundled):
    path = tree / 'bin/credits/sbom.spdx.json'
    sbom = json.loads(path.read_text())
    for name, (version, source, source_version) in bundled.items():
        spdx_id = 'SPDXRef-Package-deb-' + re.sub(r'[^A-Za-z0-9.-]', '-', name)
        sbom['packages'].append({
            'SPDXID': spdx_id, 'name': name, 'versionInfo': version, 'supplier': 'Organization: Ubuntu',
            'downloadLocation': f'https://launchpad.net/ubuntu/+source/{source}/{source_version}',
            'filesAnalyzed': False, 'licenseConcluded': 'NOASSERTION', 'licenseDeclared': 'NOASSERTION',
            'copyrightText': 'NOASSERTION',
            'externalRefs': [{'referenceCategory': 'PACKAGE-MANAGER', 'referenceType': 'purl',
                              'referenceLocator': f'pkg:deb/ubuntu/{name}@{version}?arch=amd64'}]})
        sbom['relationships'].append({'spdxElementId': 'SPDXRef-Package-Platemaker', 'relationshipType': 'CONTAINS',
                                      'relatedSpdxElement': spdx_id})
    path.write_text(json.dumps(sbom, indent=2))


def add_desktop_entry(folder, icon):
    folder.mkdir(parents=True, exist_ok=True)
    icon.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy(ROOT / 'linux/platemaker.desktop', folder)
    shutil.copy(ROOT / 'icons/pm-icon-red-256.png', icon)
    (folder / 'platemaker.desktop').chmod(FILE_MODE)
    icon.chmod(FILE_MODE)
    run('desktop-file-validate', folder / 'platemaker.desktop')


def stage(installed, tree, also=frozenset()):
    """A copy of the installed program with libvips and what it needs, their notices and SBOM entries.

    Returns the libraries left to the system, as {name: path}.
    """
    shutil.copytree(installed, tree, symlinks=True)
    bundled, system = bundle(tree, also)
    origin = packages(bundled.values())
    write_notices(tree, origin)
    add_to_sbom(tree, origin)
    return system


def make_tar(installed, version, work):
    tree = work / f'Platemaker-{version}'
    system = stage(installed, tree)
    add_desktop_entry(tree / 'share', tree / 'share/platemaker.png')
    # For install.sh: which package to ask apt for when a library is missing.
    (tree / 'share/system-packages.txt').write_text(
        ''.join(f'{name} {owner(path).split(":")[0]}\n' for name, path in sorted(system.items()) if path.is_file()))
    shutil.copy(ROOT / 'linux/install.sh', tree)
    (tree / 'install.sh').chmod(PROGRAM_MODE)
    target = OUT / f'Platemaker-{version}-linux-x86_64.tar.gz'
    run('tar', '-C', work, '--owner=0', '--group=0', '-czf', target, tree.name)
    return target


def depends(tree, work):
    """The packages that hold the libraries the tree needs, as dpkg-shlibdeps writes them: (required, recommended)."""
    (work / 'debian').mkdir()
    (work / 'debian/control').write_text('Source: platemaker\n\nPackage: platemaker\nArchitecture: amd64\n')
    own = [p for p in binaries(tree) if p != tree / GTK_PLUGIN]
    answer = run('dpkg-shlibdeps', '-O', '--ignore-missing-info', f'-l{tree / "lib"}', '-dDepends', *own,
                 '-dRecommends', tree / GTK_PLUGIN, cwd=work, stderr=subprocess.DEVNULL)
    fields = dict(re.findall(r'^shlibs:(\w+)=(.*)$', answer, re.M))
    return fields['Depends'], fields.get('Recommends', '')


def make_deb(installed, version, work):
    root = work / 'deb'
    shutil.copytree(installed, root / INSTALL_DIR, symlinks=True)
    (root / 'usr/bin').mkdir(parents=True)
    (root / 'usr/bin/platemaker').symlink_to(f'/{INSTALL_DIR}/bin/Platemaker')
    add_desktop_entry(root / 'usr/share/applications', root / 'usr/share/icons/hicolor/256x256/apps/platemaker.png')
    required, recommended = depends(installed, work)
    size = int(run('du', '-sk', root).split()[0])
    (root / 'DEBIAN').mkdir()
    (root / 'DEBIAN/control').write_text(
        f'Package: platemaker\nVersion: {version}\nArchitecture: amd64\nSection: graphics\nPriority: optional\n'
        'Maintainer: Bartlomiej Mucha <shadobadev@gmail.com>\n'
        f'Homepage: https://github.com/ShadobaDev/Platemaker-qt\nInstalled-Size: {size}\nDepends: {required}\n'
        + (f'Recommends: {recommended}\n' if recommended else '')
        + 'Description: Letters comic pages and cuts them into webtoon slices\n'
          ' Turns the pages of a comic into one strip, letters it, and cuts it into slices of the\n'
          ' height a webtoon site asks for.\n')
    target = OUT / f'platemaker_{version}_amd64.deb'
    run('dpkg-deb', '--root-owner-group', '-Zxz', '--build', root, target)
    return target


def make_appimage(installed, version, work):
    app = work / 'AppDir'
    stage(installed, app, NOT_EVERY_DESKTOP)
    add_desktop_entry(app, app / 'platemaker.png')
    (app / '.DirIcon').symlink_to('platemaker.png')
    (app / 'AppRun').symlink_to('bin/Platemaker')
    run('mksquashfs', app, work / 'image', '-root-owned', '-noappend', '-comp', 'zstd', '-quiet')
    with urllib.request.urlopen(RUNTIME_URL) as answer:
        runtime = answer.read()
    if hashlib.sha256(runtime).hexdigest() != RUNTIME_SHA256:
        sys.exit(f'{RUNTIME_URL}: not the file this script was written for')
    target = OUT / f'Platemaker-{version}-x86_64.AppImage'
    target.write_bytes(runtime + (work / 'image').read_bytes())
    target.chmod(PROGRAM_MODE)
    return target


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    build = Path(sys.argv[1]).resolve()
    version = cached(build, 'CMAKE_PROJECT_VERSION')
    if cached(build, 'CMAKE_BUILD_TYPE') != 'Release':
        sys.exit(f'{build}: not a Release build')
    OUT.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        installed = work / 'platemaker'
        run('cmake', '--install', build, '--strip', '--prefix', installed)
        for path in installed.rglob('*'):
            if path.is_dir():
                path.chmod(FOLDER_MODE)
        made = [make(installed, version, work) for make in (make_tar, make_deb, make_appimage)]
    sums = ''.join(f'{hashlib.sha256(p.read_bytes()).hexdigest()}  {p.name}\n' for p in made)
    (OUT / f'Platemaker-{version}-linux-SHA256SUMS.txt').write_text(sums)
    print(sums, end='')


if __name__ == '__main__':
    main()
