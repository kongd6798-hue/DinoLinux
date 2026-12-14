# 08 — Sicurezza

## 1. Modello di minaccia

DinoLinux è una distro desktop/server leggera. Le minacce principali:

1. Repository compromesso o pacchetto manomesso.
2. Aggiornamento parziale che lascia il sistema rotto.
3. Programma locale dannoso eseguito dall'utente.
4. Attacco di rete in entrata (servizi esposti).
5. Escalation di privilegi locale (binari setuid, permessi errati).
6. Furto del disco (solo se l'utente attiva LUKS; non default).

Non è un sistema per ambienti ad alta sicurezza (SELinux, MAC obbligatorio, certificazioni).
Chi lo usa per quello deve saperlo.

## 2. Aggiornamenti

- Ogni repository ha un indice firmato (`index.sig`, Ed25519).
- `dino-pkg update` verifica la firma **prima** di leggere l'indice.
- Un indice più vecchio del già visto viene rifiutato (protezione anti-replay/downgrade).
- TLS obbligatorio per i repository remoti; `http://` accettato solo per `localhost`.
- Frequenza: aggiornamenti di sicurezza mensili, release ogni 6 mesi, LTS del kernel.
- Nessun aggiornamento automatico silenzioso: l'utente vede il piano e conferma.
  Opzione `dino-pkg upgrade --security-only` per i soli aggiornamenti di sicurezza.

Rollback:
- Backup dei file sostituiti durante la transazione (vedi `03-dino-pkg.md`).
- `dino-pkg history` + `dino-pkg rollback <id>` per l'ultima transazione.
- Nessuno snapshot del filesystem di default (ext4). Chi vuole snapshot usa Btrfs su Desktop,
  consapevole del costo in RAM su hardware vecchio.

## 3. Firma dei pacchetti

Modello a due livelli, descritto in `03-dino-pkg.md` §9:

```
master key (offline, USB, in cassaforte)
   └─ firma trust file → chiavi repository (build server)
                           └─ firma index.sig
```

Regole operative:
- La master key non tocca mai una macchina con rete.
- La chiave repository sta su una macchina di release separata dal builder.
- La build produce pacchetti non firmati; la firma dell'indice avviene dopo il QA.
- Rotazione annuale della chiave repository; revoca nel file `trust`.
- Backup delle chiavi in due luoghi fisici diversi.
- Se una chiave è compromessa: pubblicare un avviso, ruotare, ricostruire gli indici.
  Non esiste un meccanismo di revoca automatica senza rete: l'utente deve fare `dino-pkg update`.

## 4. Permessi e utenti

- Nessun PAM: `login` (shadow, `--without-pam`), `doas` invece di `sudo`.
- `/etc/doas.conf`:

```
permit persist :wheel
permit nopass :wheel cmd dino-pkg args upgrade
```

- Nessun servizio di rete attivo di default. `sshd` è un pacchetto opzionale.
- Password: SHA-512, minimo 8 caratteri imposto dall'installer, nessun account vuoto.
- Binari setuid: solo `Xorg.wrap` (per avviare X da utente) e `mount` se necessario.
  `ping` è unprivileged (`net.ipv4.ping_group_range`), non setuid.
- `/tmp` e `/dev/shm` montati `nosuid,nodev,noexec`.
- `/home` `nosuid,nodev`.
- Umask 022; file di configurazione con password `0600`.

## 5. Sandboxing

Obiettivo: contenere un programma compromesso, senza il costo di un hypervisor.

| Strumento | Uso |
|---|---|
| bubblewrap (`bwrap`) | sandbox per browser e app non fidate; mount namespace, rete opzionale |
| seccomp | filtro syscall per i programmi che lo supportano; profilo base per il browser |
| user namespaces | necessari per bwrap; abilitati (`kernel.unprivileged_userns_clone=1`) |
| firejail | **non** usato: setuid e superficie ampia |
| Flatpak | non default: aggiunge 300 MB e un demone |
| chroot | solo per build, non come sandbox di sicurezza |

Wrapper di esempio `/usr/bin/firefox-dino`:

```sh
exec bwrap \
  --ro-bind /usr /usr \
  --dev /dev --proc /proc --tmpfs /tmp \
  --bind "$HOME/Downloads" "$HOME/Downloads" \
  --unshare-pid --unshare-net? no (serve rete) \
  --die-with-parent \
  /usr/lib/firefox/firefox "$@"
```

Nota: `--unshare-net` non si usa per il browser. Si limita il filesystem, non la rete.
Per app senza rete (viewer PDF, immagini) si aggiunge `--unshare-net`.

Il build system usa `bwrap` per compilare i pacchetti senza accesso alla rete e con `/` read-only.

## 6. Firewall

Default: **nftables**, regole minime, servizio s6 `nftables`.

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
    tcp dport 22 accept                   # solo se sshd è installato
  }
  chain forward { type filter hook forward priority 0; policy drop; }
  chain output  { type filter hook output  priority 0; policy accept; }
}
```

- Nessuna porta in ascolto di default oltre a quelle dei servizi scelti.
- `sshd` si installa solo su richiesta; la regola 22 è commentata di default.
- IPv6: stesso trattamento dell'IPv4; niente `accept` generico.
- L'utente può aggiungere regole in `/etc/nftables.d/*.nft`.

## 7. Hardening del kernel e di sistema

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

Compilazione:
- PIE, SSP, FORTIFY_SOURCE=2, RELRO, bind-now.
- Kernel con `CONFIG_STRICT_KERNEL_RWX=y`, `CONFIG_STRICT_MODULE_RWX=y`, `CONFIG_STACKPROTECTOR_STRONG=y`.
- Moduli firmati, `module.sig_enforce=1` opzionale (può rompere driver di terze parti).

Nota: mitigazioni Spectre/Meltdown attive. Su hardware molto vecchio il costo è 3-10%;
disattivarle è una scelta dell'utente, documentata, non un default.

Limitazioni da dichiarare:
- Nessun SELinux/AppArmor di default: niente MAC obbligatorio.
  Si valuta AppArmor in fase 6 se ci sono volontari per mantenerlo.
- `unprivileged_userns_clone` abilitato per bwrap: è anche una superficie d'attacco.
  Compromesso accettato e documentato.

## 8. Sicurezza del build

- Build in `bwrap` senza rete, con soli sorgenti verificati.
- Ogni sorgente ha `sha256` in `sources.lock`.
- Il builder non ha accesso alle chiavi di firma.
- Artefatti pubblicati solo dopo boot test in QEMU.
- `manifest.json` con versioni esatte per ricostruire la release.
- Log di build conservati per una release.

## 9. Segnalazione vulnerabilità

- File `SECURITY.md` con indirizzo (es. `security@dinolinux.org`) e chiave PGP.
- Tempi: conferma 72 h, fix per vulnerabilità critiche entro 7 giorni.
- Avvisi pubblicati con CVE e versione corretta.

## 10. Checklist prima di una release

- [ ] Tutti gli indici firmati e verificati da una macchina pulita.
- [ ] Nessuna chiave privata in `out/`, `sources/` o nel repository git.
- [ ] `dino-pkg verify --all` su un'installazione di prova.
- [ ] Firewall attivo e `ss -tlnp` mostra solo i servizi previsti.
- [ ] Nessun binario setuid oltre alla lista bianca.
- [ ] `lynis` (o controllo manuale) su Core e Desktop.
- [ ] Boot test su hardware reale vecchio e moderno.
