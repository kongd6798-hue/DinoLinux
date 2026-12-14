# 03 — dino-pkg

Package manager originale, scritto in C11, un solo binario statico collegato a musl.

## 1. Requisiti e non-requisiti

Requisiti: installare, rimuovere, aggiornare, risolvere dipendenze, repository remoti, cache locale,
firma dei metadati, rollback della transazione.

Non-requisiti (fase 1-6): AUR, build da sorgente lato utente, delta di pacchetto, snapshot Btrfs,
transazioni con lock globale multi-utente, rollback dell'intero sistema.

## 2. Formato pacchetto `.dpk`

```
zlib-1.3.1-1-x86_64.dpk
     └ nome ─ versione ─ release ─ arch
```

È un archivio **tar + zstd** con questa struttura:

```
./INFO
./FILES
./usr/lib/libz.so.1.3.1
./usr/include/zlib.h
./usr/share/licenses/zlib/LICENSE
./usr/share/doc/zlib/README
```

`INFO` (formato `chiave=valore`, UTF-8, una per riga):

```
pkgname=zlib
pkgver=1.3.1
pkgrel=1
arch=x86_64
pkgdesc=Libreria di compressione
url=https://zlib.net
license=Zlib
depends=musl>=1.2
makedepends=
provides=libz.so=1
conflicts=
replaces=
installed_size=412000
package_size=128000
sha256=<hash del payload>
builddate=1764547200
packager=DinoLinux <build@dinolinux.org>
preserve=/etc/zlib.conf
triggers=ldconfig
```

`FILES`: una riga per oggetto installato, usata per disinstallare e verificare:

```
usr/lib/libz.so.1.3.1|0644|root:root|2f8a...c1
usr/include/zlib.h|0644|root:root|91f2...8d
usr/lib/libz.so.1|120777|root:root|-
```

Tipi: `f` (file), `d` (directory), `l` (link), `h` (hardlink). Il formato compatto usa il primo
carattere del modo; le directory non hanno hash.

**Perché non `.deb` o `.tar.zst` "nudo"?** Il formato deve essere nostro ma semplice:
tar + zstd è leggibile con `tar --zstd`, ispezionabile, e non richiede un database binario.
Niente script di maintainer arbitrari: vedi §7.

## 3. Repository

```
https://repo.dinolinux.org/x86_64/core/
├── index.tar.zst
├── index.sig
├── zlib-1.3.1-1-x86_64.dpk
└── ...
```

`index.tar.zst` contiene un solo file `INDEX`:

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
sha256=<hash del file .dpk>
size=128000
installed=412000
depends=musl>=1.2
provides=libz.so=1
...
```

Il file `index.sig` è una firma **Ed25519 staccata** del contenuto di `index.tar.zst`.
Un pacchetto è autentico se il suo `sha256` compare nell'indice firmato. Non serve firmare
ogni `.dpk`: si firma il metadata e si verifica l'hash. Meno lavoro, stessa garanzia.

Configurazione client `/etc/dino/repos.d/core.conf`:

```
name=core
url=https://repo.dinolinux.org/$arch/core/
priority=10
enabled=1
```

`$arch` viene sostituito con `x86` o `x86_64`. Priorità bassa = preferita.

## 4. Database locale

Niente SQLite: file di testo e directory. Motivi: trasparenza, zero dipendenze, debug con `cat`,
ripristino a mano.

```
/var/lib/dino/db/
├── world                     # pacchetti installati esplicitamente (una riga per nome)
├── <nome>/
│   ├── INFO                  # copia del INFO
│   ├── FILES                 # lista file con hash
│   └── INSTALL_DATE
├── owners.idx                # cache path -> pacchetto (rigenerabile)
└── lock
```

- `owners.idx` è una cache: se manca o è corrotta, si rigenera scandendo `FILES`.
- Le scritture usano `db.new` + `rename()` atomico per ogni pacchetto, poi un commit finale.
- `lock` è un `flock()` esclusivo: un solo dino-pkg alla volta.

## 5. Risoluzione delle dipendenze

Non è un SAT solver. Per repository da poche migliaia di pacchetti un risolutore goloso con
backtracking limitato è sufficiente, prevedibile e facile da debuggare.

Algoritmo:
1. Costruisci l'insieme dei pacchetti richiesti.
2. Per ogni dipendenza `nome[op version]`:
   - cerca il candidato con versione più alta che soddisfa il vincolo;
   - considera `provides` (pacchetti virtuali, es. `sh`, `libz.so=1`);
   - se il candidato è già installato e soddisfa, non fare nulla.
3. Verifica conflitti (`conflicts`, file in conflitto).
4. Se una scelta porta a un conflitto, torna indietro (max 1000 tentativi) e prova la versione successiva.
5. Se resta irrisolvibile, mostra la catena di dipendenze e termina **senza modifiche**.

Sintassi vincoli: `foo`, `foo>=1.2`, `foo=1.2.3`, `foo<2.0`.
Confronto versioni: split su `.`, `-`, `_`; numeri confrontati come numeri, testo come testo.

## 6. Transazione

Ogni operazione che modifica il sistema è una transazione:

1. **Piano.** Calcola installazioni, aggiornamenti, rimozioni. Mostra il riepilogo (spazio, download).
2. **Download.** Cache in `/var/cache/dino/pkg/downloads/`; verifica hash e dimensione; riprende i download interrotti.
3. **Verifica.** Firma indice, hash pacchetto, controllo di file in conflitto con pacchetti non coinvolti.
4. **Staging.** Estrai in `/var/lib/dino/txn/` (stesso filesystem del root) e applica i permessi.
5. **Backup.** Sposta i file vecchi in `/var/lib/dino/txn/backup/` (hardlink quando possibile).
6. **Pre-hook.** Trigger dichiarativi, con timeout.
7. **Commit.** `rename()` dei file dallo staging alle destinazioni, aggiornamento del db.
8. **Post-hook.** `ldconfig`, `update-desktop-database`, `fc-cache` se richiesti.
9. **Pulizia.** Cancella backup e staging; libera la cache oltre il limite (default 2 GB, LRU).

Errore in un punto qualsiasi prima del commit → rollback completo. Errore dopo il commit → si segnala
e si suggerisce `dino-pkg verify`; i backup restano fino al comando successivo.

**Perché non "estraggo direttamente nel rootfs"?** Un disco pieno o un crash a metà lascerebbe
un sistema rotto. Lo staging con rename sullo stesso filesystem è quasi atomico e costa poco.

## 7. Hook e sicurezza

I pacchetti **non contengono script shell**. Contengono trigger dichiarativi:

```
triggers=ldconfig,desktop-database,icon-cache
```

`dino-pkg` esegue un piccolo insieme di azioni note, implementate in C o in script firmati
in `/usr/lib/dino/triggers/`. Vantaggi:
- un pacchetto malevolo non esegue codice arbitrario come root all'installazione;
- le transazioni sono riproducibili;
- niente `preinst` che falliscono in silenzio.

Eccezione controllata: alcuni pacchetti (kernel, bootloader, initramfs) richiedono azioni reali.
Sono nella lista bianca `script_allowed=1` e vivono solo nel repository `core`, firmato.

## 8. CLI

```
dino-pkg update                  # scarica e verifica gli indici
dino-pkg install <pkg>...
dino-pkg remove <pkg>...
dino-pkg upgrade [pkg...]
dino-pkg search <testo>
dino-pkg info <pkg>
dino-pkg list [--installed|--available]
dino-pkg files <pkg>
dino-pkg owns <path>
dino-pkg verify [--all]
dino-pkg clean
dino-pkg repo add <nome> <url> <key>
dino-pkg key add <file>
dino-pkg history
dino-pkg rollback <id>           # solo transazioni dell'ultima sessione
```

Opzioni globali: `--yes`, `--dry-run`, `--arch`, `--root <dir>`, `--verbose`, `--allow-unsigned`
(solo per repository locali di test).

## 9. Firma e chiavi

Modello a due livelli:

```
chiave master (offline, su USB)  --firma-->  chiave repository (sul server di build)
                                                    |
                                                    v
                                          index.sig di ogni repository
```

- Algoritmo: Ed25519 (implementazione Monocypher, ~2 file C, nessuna dipendenza).
- La chiave pubblica master e quella del repository stanno in `/etc/dino/keys/`.
- Rotazione: la master firma un file `trust` con le chiavi repo valide e le date.
  Se una chiave repo viene compromessa, si pubblica un nuovo `trust` e si revoca la vecchia.
- La master non è mai online. La firma degli indici avviene su una macchina di release separata.

## 10. Codice sorgente: struttura

```
pkg/dino-pkg/
├── Makefile
├── src/
│   ├── main.c            # parsing CLI, dispatch
│   ├── cli.c / cli.h
│   ├── config.c          # lettura /etc/dino/dino-pkg.conf e repos.d
│   ├── repo.c            # download HTTP(S), cache, indici
│   ├── index.c           # parser INDEX, confronto versioni
│   ├── db.c              # database locale, owners.idx, lock
│   ├── resolve.c         # grafo dipendenze, backtracking
│   ├── transaction.c     # piano, staging, commit, rollback
│   ├── archive.c         # tar+zstd via libarchive
│   ├── verify.c          # sha256/blake2b, Ed25519 (Monocypher)
│   ├── util.c            # path, stringhe, logging, errori
│   └── http.c            # client HTTP(S) minimale o libcurl static
└── tests/
    ├── version_test.c
    ├── resolve_test.sh
    └── fixtures/
```

Dipendenze: musl, libarchive (statica), zstd, Monocypher, OpenSSL o BearSSL per TLS.
Se OpenSSL è troppo grande, si usa **mbedTLS** o si delega il download a `curl` esterno
(scelta accettabile: `dino-pkg` chiama `curl`, ma solo se presente; meglio libreria statica).

Dimensione attesa del binario: 800 KB – 1.5 MB statici.

## 11. Flusso di lavoro tipico

```
utente: dino-pkg install firefox
  → aggiorna indici se più vecchi di 24h (opzionale)
  → risolve: firefox → gtk3 → ... → musl (già presente)
  → mostra 14 pacchetti, 220 MB da scaricare, 610 MB su disco
  → scarica in cache, verifica firma indice e hash
  → staging, check file in conflitto
  → commit + trigger (desktop-database, icon-cache)
  → aggiorna world e db
```

## 12. Problemi previsti

| Problema | Soluzione |
|---|---|
| Conflitto di file tra pacchetti | elenco esplicito, scelta dell'utente, `--force` solo consapevole |
| Upgrade parziale interrotto | transazione con backup + `dino-pkg verify` |
| Indice enorme (migliaia di pacchetti) | parsing in streaming, indice compresso ~1-2 MB |
| Repository lento | download parallelo (2 worker), cache, `If-Modified-Since` |
| Chiave scaduta | messaggio chiaro, `dino-pkg key add`, nessun bypass silenzioso |
| Pacchetti con file generati a runtime | `preserve` e trigger, mai hash sui file di config |
| Dipendenza circolare | rilevata, errore esplicito |
| Pacchetto x86 su x86_64 | rifiutato; `arch` è obbligatorio |
| Disco pieno durante staging | spazio verificato prima del commit |

## 13. Cosa sarebbe sbagliato

- Scrivere `dino-pkg` in shell: nessuna gestione affidabile di transazioni, hash, concorrenza.
- Usare SQLite: aggiunge 1 MB di libreria per un DB che sta in pochi file di testo.
- Firmare solo i pacchetti e non l'indice: non protegge da replay e downgrade.
- Consentire script di maintainer senza sandbox: regressione di sicurezza rispetto ai formati moderni.
