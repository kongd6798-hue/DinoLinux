# 03 — dino-pkg

Original package manager, written in C11, one static binary linked against musl.

## 1. Requirements and non-requirements

Requirements: install, remove, upgrade, resolve dependencies, remote repositories,
local cache, metadata signatures, transaction rollback.

Non-requirements (phases 1-6): AUR, user-side source builds, package deltas, Btrfs
snapshots, multi-user global lock transactions, whole-system rollback.

## 2. `.dpk` package format

```
zlib-1.3.1-1-x86_64.dpk
     └ name ─ version ─ release ─ arch
```

It is a **tar + zstd** archive with this layout:

```
./INFO
./FILES
./usr/lib/libz.so.1.3.1
./usr/include/zlib.h
./usr/share/licenses/zlib/LICENSE
./usr/share/doc/zlib/README
```

`INFO` (`key=value`, UTF-8, one per line):

```
pkgname=zlib
pkgver=1.3.1
pkgrel=1
arch=x86_64
pkgdesc=Compression library
url=https://zlib.net
license=Zlib
depends=musl>=1.2
makedepends=
provides=libz.so=1
conflicts=
replaces=
installed_size=412000
package_size=128000
sha256=<payload hash>
builddate=1764547200
packager=DinoLinux <build@dinolinux.org>
preserve=/etc/zlib.conf
triggers=ldconfig
```

`FILES`: one line per installed object, used to remove and verify:

```
usr/lib/libz.so.1.3.1|0644|root:root|2f8a...c1
usr/include/zlib.h|0644|root:root|91f2...8d
usr/lib/libz.so.1|120777|root:root|-
```

Types: `f` (file), `d` (directory), `l` (link), `h` (hardlink). The compact form uses the
first character of the mode; directories have no hash.

**Why not `.deb` or a bare `.tar.zst`?** The format must be ours but simple: tar + zstd
can be read with `tar --zstd`, is inspectable and needs no binary database.
No arbitrary maintainer scripts: see §7.

## 3. Repositories

```
https://repo.dinolinux.org/x86_64/core/
├── index.tar.zst
├── index.sig
├── zlib-1.3.1-1-x86_64.dpk
└── ...
```

`index.tar.zst` contains a single file, `INDEX`:

```
# DinoLinux repository index v1
repo=core
arch=x86_64
serial=2026-12-01.1
generated=1764547200

[pkg]
name=zlib
version=1.3.1-1
arch=x86_64
filename=zlib-1.3.1-1-x86_64.dpk
sha256=<hash of the .dpk file>
size=128000
installed=412000
depends=musl>=1.2
provides=libz.so=1
...
```

The `index.sig` file is a **detached Ed25519 signature** of the content of
`index.tar.zst`. A package is authentic if its `sha256` appears in the signed index.
There is no need to sign every `.dpk`: the metadata is signed and the hash is verified.
Less work, same guarantee.

Client configuration `/etc/dino/repos.d/core.conf`:

```
name=core
url=https://repo.dinolinux.org/$arch/core/
priority=10
enabled=1
```

`$arch` is replaced with `x86` or `x86_64`. Low priority number = preferred.

## 4. Local database

No SQLite: text files and directories. Reasons: transparency, zero dependencies, debug
with `cat`, manual recovery.

```
/var/lib/dino/db/
├── world                     # explicitly installed packages (one name per line)
├── <name>/
│   ├── INFO                  # copy of INFO
│   ├── FILES                 # file list with hashes
│   └── INSTALL_DATE
├── owners.idx                # cache path -> package (regenerable)
└── lock
```

- `owners.idx` is a cache: if it is missing or corrupt, it is rebuilt by scanning
  `FILES`.
- Writes use `db.new` + atomic `rename()` per package, then a final commit.
- `lock` is an exclusive `flock()`: one `dino-pkg` at a time.

## 5. Dependency resolution

It is not a SAT solver. For repositories with a few thousand packages, a greedy resolver
with limited backtracking is sufficient, predictable and easy to debug.

Algorithm:
1. Build the set of requested packages.
2. For each dependency `name[op version]`:
   - pick the highest version that satisfies the constraint;
   - consider `provides` (virtual packages such as `sh` or `libz.so=1`);
   - if the candidate is already installed and satisfies the constraint, do nothing.
3. Check conflicts (`conflicts`, file conflicts).
4. If a choice leads to a conflict, go back (max 1000 attempts) and try the next version.
5. If it stays unsolvable, print the dependency chain and exit **without changes**.

Constraint syntax: `foo`, `foo>=1.2`, `foo=1.2.3`, `foo<2.0`.
Version comparison: split on `.`, `-` and `_`; numbers compare as numbers, text as text.

## 6. Transaction

Every operation that changes the system is a transaction:

1. **Plan.** Compute installs, upgrades and removals. Show the summary (space, download).
2. **Download.** Cache in `/var/cache/dino/pkg/downloads/`; verify hash and size; resume
   interrupted downloads.
3. **Verify.** Index signature, package hash, file conflicts with packages outside the
   transaction.
4. **Staging.** Extract into `/var/lib/dino/txn/` (same filesystem as root) and apply
   permissions.
5. **Backup.** Move old files into `/var/lib/dino/txn/backup/` (hardlink when possible).
6. **Pre-hook.** Declarative triggers, with a timeout.
7. **Commit.** `rename()` files from staging to their destinations, update the database.
8. **Post-hook.** `ldconfig`, `update-desktop-database`, `fc-cache` when required.
9. **Cleanup.** Delete backups and staging; trim the cache beyond the limit (2 GB
   default, LRU).

An error at any point before the commit → full rollback. An error after the commit →
report it and suggest `dino-pkg verify`; backups stay until the next command.

**Why not "extract straight into the rootfs"?** A full disk or a crash halfway would
leave a broken system. Staging with rename on the same filesystem is almost atomic and
costs little.

## 7. Hooks and security

Packages **contain no shell scripts**. They contain declarative triggers:

```
triggers=ldconfig,desktop-database,icon-cache
```

`dino-pkg` runs a small set of known actions, implemented in C or in signed scripts in
`/usr/lib/dino/triggers/`. Advantages:
- a malicious package cannot run arbitrary code as root at install time;
- transactions are reproducible;
- no `preinst` scripts that fail silently.

Controlled exception: some packages (kernel, bootloader, initramfs) need real actions.
They are on the `script_allowed=1` allowlist and live only in the signed `core`
repository.

## 8. CLI

```
dino-pkg update                  # download and verify the indexes
dino-pkg install <pkg>...
dino-pkg remove <pkg>...
dino-pkg upgrade [pkg...]
dino-pkg search <text>
dino-pkg info <pkg>
dino-pkg list [--installed|--available]
dino-pkg files <pkg>
dino-pkg owns <path>
dino-pkg verify [--all]
dino-pkg clean
dino-pkg repo add <name> <url> <key>
dino-pkg key add <file>
dino-pkg history
dino-pkg rollback <id>           # only transactions of the last session
```

Global options: `--yes`, `--dry-run`, `--arch`, `--root <dir>`, `--verbose`,
`--allow-unsigned` (local test repositories only).

## 9. Signing and keys

Two-level model:

```
master key (offline, on USB)  --signs-->  repository key (on the build server)
                                                    |
                                                    v
                                          index.sig of each repository
```

- Algorithm: Ed25519 (Monocypher implementation, ~2 C files, no dependencies).
- The master public key and the repository key live in `/etc/dino/keys/`.
- Rotation: the master key signs a `trust` file with the valid repository keys and their
  dates. If a repository key is compromised, a new `trust` file is published and the old
  key is revoked.
- The master key is never online. Index signing happens on a separate release machine.

## 10. Source code layout

```
pkg/dino-pkg/
├── Makefile
├── src/
│   ├── main.c            # CLI parsing, dispatch
│   ├── cli.c / cli.h
│   ├── config.c          # reads /etc/dino/dino-pkg.conf and repos.d
│   ├── repo.c            # HTTP(S) download, cache, indexes
│   ├── index.c           # INDEX parser, version comparison
│   ├── db.c              # local database, owners.idx, lock
│   ├── resolve.c         # dependency graph, backtracking
│   ├── transaction.c     # plan, staging, commit, rollback
│   ├── archive.c         # tar+zstd through libarchive
│   ├── verify.c          # sha256/blake2b, Ed25519 (Monocypher)
│   ├── util.c            # paths, strings, logging, errors
│   └── http.c            # minimal HTTP(S) client or static libcurl
└── tests/
    ├── version_test.c
    ├── resolve_test.sh
    └── fixtures/
```

Dependencies: musl, libarchive (static), zstd, Monocypher, OpenSSL or BearSSL for TLS.
If OpenSSL is too large, use **mbedTLS**, or delegate the download to an external `curl`
(acceptable choice: `dino-pkg` calls `curl`, but only if present; a static library is
better).

Expected binary size: 800 KB – 1.5 MB static.

## 11. Typical workflow

```
user: dino-pkg install firefox
  → refresh indexes older than 24 h (optional)
  → resolve: firefox → gtk3 → ... → musl (already present)
  → show 14 packages, 220 MB to download, 610 MB on disk
  → download to cache, verify index signature and hashes
  → staging, check for file conflicts
  → commit + triggers (desktop-database, icon-cache)
  → update world and database
```

## 12. Expected problems

| Problem | Solution |
|---|---|
| File conflict between packages | explicit list, user choice, `--force` only with clear intent |
| Interrupted partial upgrade | transaction with backup + `dino-pkg verify` |
| Huge index (thousands of packages) | streaming parser, compressed index ~1-2 MB |
| Slow repository | parallel download (2 workers), cache, `If-Modified-Since` |
| Expired key | clear message, `dino-pkg key add`, no silent bypass |
| Packages with runtime-generated files | `preserve` and triggers, never hash config files |
| Circular dependency | detected, explicit error |
| x86 package on x86_64 | refused; `arch` is mandatory |
| Full disk during staging | space checked before the commit |

## 13. What would be wrong

- Writing `dino-pkg` in shell: no reliable handling of transactions, hashes or
  concurrency.
- Using SQLite: adds 1 MB of library for a database that fits in a few text files.
- Signing only the packages and not the index: no protection against replay and
  downgrade.
- Allowing maintainer scripts without a sandbox: a security regression compared with
  modern formats.
