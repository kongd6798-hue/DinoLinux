# THE SECURITY PART IS NOT ACTIVE RIGHT NOW



# Security policy

DinoLinux is an early development project. It is not ready for production and it has
not been audited.

## Report a vulnerability

Do **not** open a public issue for a security problem.

Send a report to `security@dinolinux.org` with:

- the affected version or ISO name;
- the steps to reproduce;
- the impact you expect;
- any log, screenshot or proof of concept.

If you prefer, encrypt the report with the project PGP key. No key is published yet;
until then, state in the email that you need one and wait for the reply before you
send details.

## What to expect

| Step | Time |
|---|---|
| We confirm that we received the report | 72 hours |
| First assessment | 7 days |
| Fix for a critical problem | 7 days, if possible |
| Public advisory with the CVE and the fixed version | after the fix |

This project has a small team. We reply as fast as we can, but we cannot promise a
service level.

## Current limits you must know

- Secure Boot is not supported. You must turn it off to boot.
- Repositories are not signed yet, because `dino-pkg` does not exist yet.
- The live image uses a default password (`Dinol1nux2026`). Change it at once.
- No installer exists, so no disk is written and no data is deleted.
- SELinux and AppArmor are not used.
- The build system is not hardened against a compromised host.

## Scope

In scope: the build scripts, the recipes, `dino-pkg` when it exists, the installer
when it exists, the packages this repository produces and the release artifacts.
Out of scope: upstream Debian packages, QEMU, and problems that need physical access
to an unlocked machine.

## Good practice for testers

Run test images in a virtual machine. Do not use a test ISO on a machine with data
you care about. The live image has no persistence, but mistakes happen.
