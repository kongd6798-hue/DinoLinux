# 08 — Security

## 1. Threat model

DinoLinux is a light desktop/server distribution. The main threats:

1. A compromised repository or a tampered package.
2. A partial upgrade that leaves the system broken.
3. A harmful local program run by the user.
4. An incoming network attack (exposed services).
5. Local privilege escalation (setuid binaries, wrong permissions).
6. Disk theft (only if the user enables LUKS; not the default).

It is not a system for high-security environments (SELinux, mandatory MAC,
certifications). Anyone who uses it for that must know.

## 2. Updates

- Every repository has a signed index (`index.sig`, Ed25519).
- `dino-pkg update` verifies the signature **before** reading the index.
- An index older than one already seen is refused (anti-replay/downgrade protection).
- TLS mandatory for remote repositories; `http://` accepted only for `localhost`.
- Frequency: monthly security updates, a release every 6 months, kernel LTS.
- No silent automatic updates: the user sees the plan and confirms.
  Option `dino-pkg upgrade --security-only` for security updates alone.

Rollback:
- Backup of replaced files during the transaction (see `03-dino-pkg.md`).
- `dino-pkg history` + `dino-pkg rollback <id>` for the last transaction.
- No filesystem snapshots by default (ext4). Users who want snapshots use Btrfs on
  Desktop and accept the RAM cost on old hardware.

## 3. Package signing

Two-level model, described in `03-dino-pkg.md` §9:

```
master key (offline, USB, in a safe)
   └─ signs the trust file → repository keys (build server)
                               └─ sign index.sig
```

Operating rules:
- The master key never touches a machine with network access.
- The repository key lives on a release machine separate from the builder.
- The build produces unsigned packages; the index is signed after QA.
- Annual rotation of the repository key; revocation in the `trust` file.
- Key backups in two different physical places.
- If a key is compromised: publish a notice, rotate, rebuild the indexes.
  There is no automatic revocation without network: the user must run `dino-pkg update`.

## 4. Permissions and users

- No PAM: `login` (shadow, `--without-pam`), `doas` instead of `sudo`.
- `/etc/doas.conf`:

```
permit persist :wheel
permit nopass :wheel cmd dino-pkg args upgrade
```

- No network service active by default. `sshd` is an optional package.
- Passwords: SHA-512, minimum 8 characters enforced by the installer, no empty accounts.
- Setuid binaries: only `Xorg.wrap` (to start X as a user) and `mount` if needed.
  `ping` is unprivileged (`net.ipv4.ping_group_range`), not setuid.
- `/tmp` and `/dev/shm` mounted `nosuid,nodev,noexec`.
- `/home` `nosuid,nodev`.
- Umask 022; configuration files with passwords `0600`.

## 5. Sandboxing

Goal: contain a compromised program without the cost of a hypervisor.

| Tool | Use |
|---|---|
| bubblewrap (`bwrap`) | sandbox for the browser and untrusted apps; mount namespace, optional network |
| seccomp | syscall filter for programs that support it; base profile for the browser |
| user namespaces | required by bwrap; enabled (`kernel.unprivileged_userns_clone=1`) |
| firejail | **not** used: setuid and broad attack surface |
| Flatpak | not default: adds 300 MB and a daemon |
| chroot | build only, not as a security sandbox |

Example wrapper `/usr/bin/firefox-dino`:

```sh
exec bwrap \
  --ro-bind /usr /usr \
  --dev /dev --proc /proc --tmpfs /tmp \
  --bind "$HOME/Downloads" "$HOME/Downloads" \
  --unshare-pid \
  --die-with-parent \
  /usr/lib/firefox/firefox "$@"
```

Note: `--unshare-net` is not used for the browser. The filesystem is limited, the
network is not. For apps that need no network (PDF or image viewers), add
`--unshare-net`.

The build system uses `bwrap` to build packages without network access and with `/`
read-only.

## 6. Firewall

Default: **nftables**, minimal rules, s6 service `nftables`.

```
table inet filter {
  chain input {
    type filter hook input priority 0; policy drop;
    iif lo accept
    ct state established,related accept
    ct state invalid drop
    ip protocol icmp accept
    ip6 nexthdr icmpv6 accept
    udp sport 67 udp dport 68 accept      # DHCP client
    tcp dport 22 accept                   # only if sshd is installed
  }
  chain forward { type filter hook forward priority 0; policy drop; }
  chain output  { type filter hook output  priority 0; policy accept; }
}
```

- No listening port by default beyond those of the chosen services.
- `sshd` is installed only on request; the port 22 rule is commented out by default.
- IPv6: same treatment as IPv4; no generic `accept`.
- The user can add rules in `/etc/nftables.d/*.nft`.

## 7. Kernel and system hardening

`/etc/sysctl.d/90-dino-hardening.conf`:

```
kernel.kptr_restrict = 2
kernel.dmesg_restrict = 1
kernel.yama.ptrace_scope = 1
kernel.unprivileged_bpf_disabled = 1
net.core.bpf_jit_harden = 2
kernel.randomize_va_space = 2
fs.protected_hardlinks = 1
fs.protected_symlinks = 1
fs.protected_fifos = 2
fs.protected_regular = 2
```

Compilation:
- PIE, SSP, FORTIFY_SOURCE=2, RELRO, bind-now.
- Kernel with `CONFIG_STRICT_KERNEL_RWX=y`, `CONFIG_STRICT_MODULE_RWX=y`,
  `CONFIG_STACKPROTECTOR_STRONG=y`.
- Signed modules, optional `module.sig_enforce=1` (can break third-party drivers).

Note: Spectre/Meltdown mitigations are on. On very old hardware the cost is 3-10%;
disabling them is a documented user choice, not a default.

Limits to state:
- No SELinux/AppArmor by default: no mandatory MAC.
  AppArmor is considered for phase 6 if volunteers maintain it.
- `unprivileged_userns_clone` enabled for bwrap: it is also an attack surface.
  Accepted and documented trade-off.

## 8. Build security

- Builds in `bwrap` without network, with verified sources only.
- Every source has a `sha256` in `sources.lock`.
- The builder has no access to the signing keys.
- Artifacts are published only after a QEMU boot test.
- `manifest.json` with exact versions, to rebuild the release.
- Build logs kept for one release.

## 9. Vulnerability reporting

- `SECURITY.md` with an address (for example `security@dinolinux.org`) and a PGP key.
- Timings: confirmation within 72 h, fix for critical vulnerabilities within 7 days.
- Advisories published with the CVE and the fixed version.

## 10. Checklist before a release

- [ ] All indexes signed and verified from a clean machine.
- [ ] No private key in `out/`, `sources/` or the git repository.
- [ ] `dino-pkg verify --all` on a test installation.
- [ ] Firewall active and `ss -tlnp` shows only the expected services.
- [ ] No setuid binary outside the allowlist.
- [ ] `lynis` (or a manual check) on Core and Desktop.
- [ ] Boot test on real old and modern hardware.
