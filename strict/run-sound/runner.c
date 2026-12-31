// Runs each program of rs_programs in a process of its own and says how it ended: "number status output".
// It ends every generated file, and is '__unsafe' since what it does with processes is not what is tested.
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

extern void (*const rs_programs[])(void);
extern const int rs_numbers[], rs_count;
static _Thread_local unsigned output;
static _Thread_local int notes, to_parent;

__unsafe static void end(void) {
    __unsafe { write(to_parent, &output, sizeof output); }
    _exit(0);
}

void rs_note(int v) {
    output = (output ^ (unsigned)v) * 16777619u + 1;
    // A generated loop may never end; what it did so far is what counts.
    if (++notes > 20000) __unsafe { end(); }
}

int *_Static _Nullable get(void) {
    static int cell, gets;
    __unsafe {
        cell = (int)(gets++ * 2654435761u >> 7);
        return gets % 3 ? &cell : 0;
    }
}

// What the calls before left on the stack, for a local that is read before it is set.
__attribute__((noinline)) __unsafe static void dirty(void) {
    volatile char old[1 << 16];
    for (int i = 0; i < 1 << 16; i++) old[i] = 0x5a;
}

__unsafe int main(int argc, char **argv) {
    for (int k = 0; k < rs_count; k++) {
        int fds[2], status = 0;
        unsigned said = 0;
        if (pipe(fds)) return 2;
        fflush(stdout);
        fprintf(stderr, "@@@ %d\n", rs_numbers[k]);
        pid_t child = fork();
        if (!child) {
            alarm(5);
            to_parent = fds[1];
            dup2(open("/dev/null", O_WRONLY), 1);
            dirty();
            rs_programs[k]();
            end();
        }
        close(fds[1]);
        read(fds[0], &said, sizeof said);
        close(fds[0]);
        waitpid(child, &status, 0);
        printf("%d %s%d %u\n", rs_numbers[k], WIFSIGNALED(status) ? "signal " : "exit ", WIFSIGNALED(status) ? WTERMSIG(status) : WEXITSTATUS(status), said);
    }
    return 0;
}

// Each program runs on one thread, so a lock has nothing to do. Defined under other names, since only the address of a
// global lock can be locked, and a parameter is not one.
void rs_lock(struct mutex *l) __asm__("lock");
void rs_unlock(struct mutex *l) __asm__("unlock");
void rs_lock(struct mutex *l) {}
void rs_unlock(struct mutex *l) {}
