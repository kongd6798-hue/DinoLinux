/* dino-sudo - esecuzione di comandi come un altro utente.
 *
 * Sostituisce sudo in un sistema senza PAM e senza libc dinamica:
 * legge /etc/passwd, /etc/group e /etc/shadow da solo, verifica la
 * password con crypt(3) e poi cambia utente.
 *
 * Regole accettate in /etc/sudoers, una per riga:
 *
 *   utente  ALL=(ALL:ALL) ALL
 *   %gruppo ALL=(ALL:ALL) ALL
 *
 * Uso: sudo [-u utente] [-i] [-s] [-n] [-S] [-k] comando [argomenti]
 *   -u utente  esegue come quell'utente (default: root)
 *   -i         shell di login dell'utente (come "su -")
 *   -s         shell dell'utente, senza login
 *   -n         non chiede la password; fallisce se non e' possibile
 *   -S         legge la password da stdin invece che dal terminale
 *   -k         nessun effetto: la password si chiede sempre
 *
 * Compilato statico: nessuna libreria esterna al rootfs.
 */
#define _GNU_SOURCE
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>
#include <crypt.h>
#include <grp.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>

#define SUDOERS_FILE "/etc/sudoers"
#define PASSWD_FILE "/etc/passwd"
#define GROUP_FILE "/etc/group"
#define SHADOW_FILE "/etc/shadow"
#define SAFE_PATH "/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin"

struct account {
    unsigned int uid;
    unsigned int gid;
    char home[256];
    char shell[256];
};

static void error(const char *msg)
{
    fprintf(stderr, "sudo: %s\n", msg);
}

/* split - divide s sui ':' e tiene anche i campi vuoti.
 * Ritorna il numero di campi scritti in out, fino a max. */
static int split(char *s, char delim, char **out, int max)
{
    int n = 0;
    char *start = s;

    for (char *p = s;; p++) {
        if (*p == delim || *p == '\0') {
            char saved = *p;
            *p = '\0';
            if (n < max)
                out[n++] = start;
            if (saved == '\0')
                break;
            start = p + 1;
        }
    }
    return n;
}

static void chomp(char *s)
{
    s[strcspn(s, "\r\n")] = '\0';
}

/* passwd_lookup <nome> [uid] - cerca una voce di /etc/passwd. */
static int passwd_lookup(const char *name, unsigned int uid, struct account *acc,
                         char *found_name, size_t name_len)
{
    FILE *f = fopen(PASSWD_FILE, "r");
    char line[1024];
    int found = 0;

    if (!f)
        return 0;
    while (fgets(line, sizeof line, f)) {
        char *field[7];
        int n;

        chomp(line);
        n = split(line, ':', field, 7);
        if (n < 7)
            continue;
        if (name && strcmp(field[0], name) != 0)
            continue;
        if (!name && (unsigned int)strtoul(field[2], NULL, 10) != uid)
            continue;

        acc->uid = (unsigned int)strtoul(field[2], NULL, 10);
        acc->gid = (unsigned int)strtoul(field[3], NULL, 10);
        snprintf(acc->home, sizeof acc->home, "%s", field[5]);
        snprintf(acc->shell, sizeof acc->shell, "%s", field[6]);
        if (found_name)
            snprintf(found_name, name_len, "%s", field[0]);
        found = 1;
        break;
    }
    fclose(f);
    return found;
}

/* shadow_hash - seconda colonna di /etc/shadow per quell'utente. */
static int shadow_hash(const char *user, char *out, size_t len)
{
    FILE *f = fopen(SHADOW_FILE, "r");
    char line[1024];
    int found = 0;

    if (!f)
        return 0;
    while (fgets(line, sizeof line, f)) {
        char *field[2];

        chomp(line);
        if (split(line, ':', field, 2) < 2)
            continue;
        if (strcmp(field[0], user) != 0)
            continue;
        snprintf(out, len, "%s", field[1]);
        found = 1;
        break;
    }
    fclose(f);
    return found;
}

/* group_has_user - l'utente appartiene al gruppo (gid o elenco membri)? */
static int group_has_user(const char *group, const char *user,
                          unsigned int primary_gid)
{
    FILE *f = fopen(GROUP_FILE, "r");
    char line[1024];
    int found = 0;

    if (!f)
        return 0;
    while (fgets(line, sizeof line, f)) {
        char *field[4];
        int n;

        chomp(line);
        n = split(line, ':', field, 4);
        if (n < 3 || strcmp(field[0], group) != 0)
            continue;
        if ((unsigned int)strtoul(field[2], NULL, 10) == primary_gid) {
            found = 1;
            break;
        }
        if (n >= 4) {
            char *member = strtok(field[3], ",");

            while (member) {
                if (strcmp(member, user) == 0) {
                    found = 1;
                    break;
                }
                member = strtok(NULL, ",");
            }
        }
        break;
    }
    fclose(f);
    return found;
}

/* allowed - l'utente e' elencato in /etc/sudoers? */
static int allowed(const char *user, const struct account *acc)
{
    FILE *f = fopen(SUDOERS_FILE, "r");
    char line[1024];
    int ok = 0;

    if (!f) {
        error("manca /etc/sudoers");
        return 0;
    }
    while (fgets(line, sizeof line, f)) {
        char spec[128];
        char *p = line;
        char *comment = strchr(line, '#');
        size_t i = 0;

        if (comment)
            *comment = '\0';
        while (*p == ' ' || *p == '\t')
            p++;
        if (*p == '\0' || *p == '\n')
            continue;
        while (*p && !isspace((unsigned char)*p) && i < sizeof spec - 1)
            spec[i++] = *p++;
        spec[i] = '\0';
        while (*p == ' ' || *p == '\t')
            p++;
        /* L'host deve essere ALL: i file con host specifici non valgono. */
        if (strncmp(p, "ALL", 3) != 0)
            continue;
        if (spec[0] == '%') {
            if (group_has_user(spec + 1, user, acc->gid))
                ok = 1;
        } else if (strcmp(spec, user) == 0) {
            ok = 1;
        }
        if (ok)
            break;
    }
    fclose(f);
    return ok;
}

/* ask_password - legge la password dal terminale senza mostrarla.
 *
 * Niente stdio: open/read/write diretti sul terminale. TCSANOW non
 * svuota la coda di input, quindi una password gia' scritta non si perde.
 */
static int ask_password(const char *user, char *buf, size_t len)
{
    int fd = open("/dev/tty", O_RDWR);
    char prompt[128];
    struct termios saved;
    struct termios quiet;
    int echo_off;
    size_t got = 0;

    if (fd < 0) {
        error("nessun terminale per chiedere la password");
        return 0;
    }

    snprintf(prompt, sizeof prompt, "password for %s: ", user);
    if (write(fd, prompt, strlen(prompt)) < 0)
        error("avviso: prompt non scritto");

    echo_off = tcgetattr(fd, &saved) == 0;
    if (echo_off) {
        quiet = saved;
        quiet.c_lflag &= ~ECHO;
        tcsetattr(fd, TCSANOW, &quiet);
    }

    while (got + 1 < len) {
        char c;
        ssize_t n = read(fd, &c, 1);

        if (n <= 0)
            break;
        if (c == '\n' || c == '\r')
            break;
        buf[got++] = c;
    }
    buf[got] = '\0';

    if (echo_off)
        tcsetattr(fd, TCSANOW, &saved);
    if (write(fd, "\n", 1) < 0)
        error("avviso: a capo non scritto");
    close(fd);
    return got > 0;
}

static int password_ok(const char *user, const char *password)
{
    static char hash[512];
    char *calc;

    if (!shadow_hash(user, hash, sizeof hash)) {
        error("utente senza voce in /etc/shadow");
        return 0;
    }
    if (hash[0] == '\0' || hash[0] == '!' || hash[0] == '*') {
        error("account senza password o bloccato");
        return 0;
    }
    calc = crypt(password, hash);
    return calc && strcmp(calc, hash) == 0;
}

static void usage(void)
{
    fprintf(stderr,
            "uso: sudo [-u utente] [-i] [-s] [-n] [-S] comando [argomenti]\n");
}

int main(int argc, char **argv)
{
    char invoker[64] = "";
    struct account invoker_acc;
    struct account target_acc;
    const char *target = "root";
    const char *command = NULL;
    char password[256];
    char shell_argv0[288];
    char *cmd_argv[2];
    int login_shell = 0;
    int plain_shell = 0;
    int no_prompt = 0;
    int from_stdin = 0;
    int i;

    if (getuid() != 0) {
        if (!passwd_lookup(NULL, getuid(), &invoker_acc, invoker,
                           sizeof invoker)) {
            error("utente corrente non trovato in /etc/passwd");
            return 1;
        }
    }

    for (i = 1; i < argc; i++) {
        const char *opt;

        if (argv[i][0] != '-' || argv[i][1] == '\0')
            break;
        opt = argv[i] + 1;
        for (; *opt; opt++) {
            int takes_arg = 0;

            switch (*opt) {
            case 'i':
                login_shell = 1;
                break;
            case 's':
                plain_shell = 1;
                break;
            case 'n':
                no_prompt = 1;
                break;
            case 'S':
                from_stdin = 1;
                break;
            case 'k':
                break;
            case 'u':
                if (opt[1]) {
                    target = opt + 1;
                } else if (i + 1 < argc) {
                    target = argv[++i];
                } else {
                    error("-u senza utente");
                    return 1;
                }
                takes_arg = 1;
                break;
            case 'h':
                usage();
                return 0;
            default:
                error("opzione non supportata");
                usage();
                return 1;
            }
            if (takes_arg)
                break;
        }
    }

    if (i < argc)
        command = argv[i];
    if (!command && !login_shell && !plain_shell) {
        usage();
        return 1;
    }

    if (!passwd_lookup(target, 0, &target_acc, NULL, 0)) {
        error("utente sconosciuto");
        return 1;
    }

    if (getuid() != 0) {
        if (!allowed(invoker, &invoker_acc)) {
            error("l'utente non puo' usare sudo");
            return 1;
        }
        if (no_prompt) {
            error("serve la password");
            return 1;
        }
        if (from_stdin) {
            if (!fgets(password, sizeof password, stdin)) {
                error("password assente su stdin");
                return 1;
            }
            chomp(password);
        } else if (!ask_password(invoker, password, sizeof password)) {
            return 1;
        }
        if (!password_ok(invoker, password)) {
            /* Ritardo: rallenta i tentativi a ripetizione. */
            sleep(1);
            error("password errata");
            return 1;
        }
        memset(password, 0, sizeof password);
    }

    umask(022);
    if (setgroups(0, NULL) != 0)
        error("avviso: setgroups non riuscito");
    if (setgid(target_acc.gid) != 0) {
        error("setgid non riuscito");
        return 1;
    }
    if (setuid(target_acc.uid) != 0) {
        error("setuid non riuscito");
        return 1;
    }

    setenv("PATH", SAFE_PATH, 1);
    if (getuid() != 0 || invoker[0])
        setenv("SUDO_USER", invoker, 1);
    {
        char buf[32];

        snprintf(buf, sizeof buf, "%u", getuid());
        setenv("SUDO_UID", buf, 1);
        snprintf(buf, sizeof buf, "%u", getgid());
        setenv("SUDO_GID", buf, 1);
    }

    if (login_shell || plain_shell || strcmp(target, "root") != 0) {
        const char *base = strrchr(target_acc.shell, '/');

        base = base ? base + 1 : target_acc.shell;
        setenv("HOME", target_acc.home, 1);
        setenv("SHELL", target_acc.shell, 1);
        setenv("USER", target, 1);
        setenv("LOGNAME", target, 1);
    }

    if (login_shell || plain_shell) {
        const char *shell = target_acc.shell[0] ? target_acc.shell : "/bin/sh";
        const char *base = strrchr(shell, '/');

        base = base ? base + 1 : shell;
        if (target_acc.home[0] && chdir(target_acc.home) != 0)
            error("avviso: home non accessibile");
        if (login_shell)
            snprintf(shell_argv0, sizeof shell_argv0, "-%s", base);
        else
            snprintf(shell_argv0, sizeof shell_argv0, "%s", base);
        cmd_argv[0] = shell_argv0;
        cmd_argv[1] = NULL;
        execv(shell, cmd_argv);
        error("shell non eseguibile");
        return 1;
    }

    execvp(command, &argv[i]);
    error("comando non eseguibile");
    return 1;
}
