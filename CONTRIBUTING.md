# Contributing to DinoLinux

Thank you for your interest. This project is in early development, so please open an
issue before you write a large change.

## Language

The official language of this repository is **English (en_US)**. Write code comments,
documentation, commit messages, issue reports and pull requests in English. Do not mix
Italian and English in one file. Translations for the installer belong in
`i18n/locales/`, not in the documentation.

## Before you start

1. Read `docs/00-project-status.md`. It says what exists and what is only planned.
2. Read `docs/09-roadmap.md`. A feature outside the current phase is usually too early.
3. Open an issue that describes the problem, the expected result and the test you will
   run. For a bug, include the command, the log and the exact output.

## What a good change looks like

- Small and focused: one problem per pull request.
- Tested: say which command you ran and what it printed.
- Honest: if a check failed, say so. Do not hide it.
- Documented: update the matching file in `docs/` when behaviour changes.
- English: comments, messages and documentation.

## Development setup

Builds run on a Linux host. Debian and WSL Debian are both tested.

```sh
make check                  # script syntax and i18n validation
make rootfs-lite            # needs root: debootstrap
make iso-lite
make test-lite              # QEMU boot and desktop checks
```

Tools you need: `qemu-system-x86_64`, `grub-mkrescue`, `xorriso`, `mtools`,
`mksquashfs`, `debootstrap`, `shellcheck`, Python 3, `netpbm` and, to build the
login screen, `gcc`, `pkg-config`, `libcairo2-dev`, `libpango1.0-dev` and
`libx11-dev`.

## Tests

Run the smallest test that covers your change:

| Change | Test |
|---|---|
| Shell script or recipe | `make check` |
| Translations | `make i18n-check` |
| Boot or init | `make test-bios` |
| Network | `make test-net` |
| Users and permissions | `make test-security` |
| Lite desktop or theme | `make test-lite` |

For a UI change, attach a screenshot from a real QEMU run. A mockup is not evidence.

## Commits and pull requests

- One or two sentences in the commit message that say **why** the change exists.
- Reference the issue: `Fixes #12`.
- In the pull request, list what you changed, how you tested it and what you did
  not test.
- Do not bump versions or edit `CHANGELOG.md` release sections; the maintainer does
  that at release time.

## AI assistance

AI tools are allowed and useful. You stay responsible for the result: review the
output, understand it, and run the test. Do not submit code you cannot explain.
Do not describe the project as "fully AI generated" or "an AI made operating
system" in documentation or in public posts.

## Security

Do not open a public issue for a vulnerability. Follow `SECURITY.md`.

## Licence

DinoLinux's original code, build scripts, configuration files, and documentation in this repository are released under the MIT Licence (see LICENSE).

Upstream software fetched and built by the pipeline (such as the Linux kernel under GPLv2, musl under MIT, and s6 under ISC) remains under its respective original licence.
