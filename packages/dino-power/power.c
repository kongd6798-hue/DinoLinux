/* dino-power - spegnimento e riavvio per l'ambiente grafico.
 *
 * Piccolo programma setuid root con un solo compito: permettere a un
 * utente del gruppo wheel di spegnere o riavviare la macchina senza
 * password. Non accetta comandi arbitrari: solo "shutdown" e "reboot".
 *
 * Uso: dino-power shutdown|reboot
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define GROUP_FILE "/etc/group"
#define WHEEL "wheel"

/* in_group - l'utente corrente e' nel gruppo? (uid primario o elenco) */
static int in_group(const char *name)
{
    FILE *f = fopen(GROUP_FILE, "r");
    char line[1024];
    int found = 0;
    unsigned int my_gid = getgid();

    if (!f)
        return 0;
    while (fgets(line, sizeof line, f)) {
        char *field[4];
        int n = 0;
        char *start = line;
        char *p;

        line[strcspn(line, "\r\n")] = '\0';
        for (p = line;; p++) {
            if (*p == ':' || *p == '\0') {
                char saved = *p;

                *p = '\0';
                if (n < 4)
                    field[n++] = start;
                if (saved == '\0')
                    break;
                start = p + 1;
            }
        }
        if (n < 3 || strcmp(field[0], name) != 0)
            continue;
        if ((unsigned int)strtoul(field[2], NULL, 10) == my_gid) {
            found = 1;
            break;
        }
        if (n >= 4) {
            char *member = strtok(field[3], ",");

            while (member) {
                if (strcmp(member, getenv("USER") ? getenv("USER") : "") == 0) {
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

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "uso: dino-power shutdown|reboot\n");
        return 1;
    }
    if (getuid() != 0 && !in_group(WHEEL)) {
        fprintf(stderr, "dino-power: permesso negato (serve il gruppo wheel)\n");
        return 1;
    }

    if (strcmp(argv[1], "shutdown") == 0) {
        execl("/sbin/poweroff", "poweroff", "-f", (char *)NULL);
    } else if (strcmp(argv[1], "reboot") == 0) {
        execl("/sbin/reboot", "reboot", "-f", (char *)NULL);
    } else {
        fprintf(stderr, "dino-power: azione non supportata\n");
        return 1;
    }
    perror("dino-power");
    return 1;
}
