// mini_shell.c
// Simple Unix-like shell: supports commands, args, cd, exit, I/O redir, pipes, background (&)
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <errno.h>

#define MAXLINE 4096
#define MAXTOK 128

// Utility: trim leading/trailing spaces
char *trim(char *s) {
    while(*s && (*s==' '||*s=='\t' || *s=='\n')) s++;
    char *end = s + strlen(s) - 1;
    while(end>s && (*end==' '||*end=='\t' || *end=='\n')) { *end = '\0'; end--; }
    return s;
}

// Tokenize by spaces but keep >, <, |, &
int tokenize(char *line, char **tokens) {
    int nt = 0;
    char *p = line;
    while(*p) {
        while(*p==' '||*p=='\t'||*p=='\n') p++;
        if (!*p) break;
        if (*p=='>' || *p=='<' || *p=='|' || *p=='&') {
            tokens[nt++] = strndup(p,1);
            p++;
        } else {
            char *start = p;
            while(*p && *p!=' ' && *p!='\t' && *p!='\n' && *p!='>' && *p!='<' && *p!='|' && *p!='&') p++;
            int len = p - start;
            tokens[nt++] = strndup(start, len);
        }
    }
    tokens[nt] = NULL;
    return nt;
}

void free_tokens(char **t, int n) {
    for(int i=0;i<n;i++) free(t[i]);
}

// Execute a single command (no pipes) with possible redirection, background flag
void exec_command(char **argv, int background, char *infile, char *outfile, int append) {
    pid_t pid = fork();
    if (pid < 0) { perror("fork"); return; }
    if (pid == 0) {
        // child
        if (infile) {
            int fd = open(infile, O_RDONLY);
            if (fd < 0) { perror("open infile"); exit(1); }
            dup2(fd, STDIN_FILENO); close(fd);
        }
        if (outfile) {
            int flags = O_WRONLY | O_CREAT | (append?O_APPEND:O_TRUNC);
            int fd = open(outfile, flags, 0644);
            if (fd < 0) { perror("open outfile"); exit(1); }
            dup2(fd, STDOUT_FILENO); close(fd);
        }
        execvp(argv[0], argv);
        perror("execvp");
        exit(1);
    } else {
        // parent
        if (!background) {
            int status;
            waitpid(pid, &status, 0);
        } else {
            printf("[bg] pid %d\n", pid);
        }
    }
}

// Launch pipeline of n commands; each command: argv list, possible redirs only on ends
void launch_pipeline(char ***cmds, int *argc_list, int n, int background, char *infile, char *outfile, int append) {
    int prev_fd = -1;
    int pipefd[2];
    pid_t pids[n];
    for (int i = 0; i < n; ++i) {
        if (i < n-1) {
            if (pipe(pipefd) < 0) { perror("pipe"); return; }
        }
        pid_t pid = fork();
        if (pid < 0) { perror("fork"); return; }
        if (pid == 0) {
            // child
            if (prev_fd != -1) {
                dup2(prev_fd, STDIN_FILENO);
                close(prev_fd);
            } else if (infile && i==0) {
                int fd = open(infile, O_RDONLY);
                if (fd < 0) { perror("open infile"); exit(1); }
                dup2(fd, STDIN_FILENO); close(fd);
            }
            if (i < n-1) {
                close(pipefd[0]);
                dup2(pipefd[1], STDOUT_FILENO);
                close(pipefd[1]);
            } else if (outfile && i==n-1) {
                int flags = O_WRONLY | O_CREAT | (append?O_APPEND:O_TRUNC);
                int fd = open(outfile, flags, 0644);
                if (fd < 0) { perror("open outfile"); exit(1); }
                dup2(fd, STDOUT_FILENO); close(fd);
            }
            execvp(cmds[i][0], cmds[i]);
            perror("execvp");
            exit(1);
        } else {
            pids[i] = pid;
            if (prev_fd != -1) close(prev_fd);
            if (i < n-1) {
                close(pipefd[1]);
                prev_fd = pipefd[0];
            }
        }
    }
    if (!background) {
        for (int i=0;i<n;i++) waitpid(pids[i], NULL, 0);
    } else {
        printf("[bg] pipeline pids:");
        for (int i=0;i<n;i++) printf(" %d", pids[i]);
        printf("\n");
    }
}

int main() {
    char line[MAXLINE];
    char *tokens[MAXTOK];
    while (1) {
        char cwd[512];
        if (getcwd(cwd, sizeof(cwd))) printf("%s$ ", cwd);
        else printf("$ ");
        if (!fgets(line, sizeof(line), stdin)) { printf("\n"); break; }
        char *ln = trim(line);
        if (strlen(ln) == 0) continue;

        int nt = tokenize(ln, tokens);
        if (nt == 0) continue;

        // handle builtins: cd, exit
        if (strcmp(tokens[0], "exit") == 0) {
            free_tokens(tokens, nt);
            break;
        }
        if (strcmp(tokens[0], "cd") == 0) {
            if (nt >= 2) {
                if (chdir(tokens[1]) != 0) perror("cd");
            } else {
                char *home = getenv("HOME");
                if (home) chdir(home);
            }
            free_tokens(tokens, nt);
            continue;
        }

        // parse tokens into pipeline segments split by '|'
        // collect each command tokens
        char *infile = NULL, *outfile = NULL;
        int append = 0;
        int background = 0;

        // find background token '&' at end optionally
        if (nt >= 1 && strcmp(tokens[nt-1], "&") == 0) {
            background = 1;
            free(tokens[nt-1]);
            tokens[nt-1] = NULL;
            nt--;
        }

        // Build array of command lists
        char **cmds_storage[MAXTOK];
        int argc_list[MAXTOK];
        int cmd_count = 0;
        char *current_argv[MAXTOK];
        int curc = 0;
        for (int i=0;i<nt;i++) {
            char *t = tokens[i];
            if (strcmp(t, "<") == 0) {
                if (i+1 < nt) { infile = strdup(tokens[++i]); free(tokens[i]); tokens[i]=NULL; }
            } else if (strcmp(t, ">") == 0 || strcmp(t, ">>") == 0) {
                if (strcmp(t, ">>") == 0) append = 1;
                if (i+1 < nt) { outfile = strdup(tokens[++i]); free(tokens[i]); tokens[i]=NULL; }
            } else if (strcmp(t, "|") == 0) {
                // end current argv
                current_argv[curc] = NULL;
                // copy argv into allocated array
                int a = curc;
                cmds_storage[cmd_count] = malloc((a+1)*sizeof(char*));
                for (int j=0;j<a;j++) cmds_storage[cmd_count][j] = strdup(current_argv[j]);
                cmds_storage[cmd_count][a] = NULL;
                argc_list[cmd_count] = a;
                cmd_count++;
                curc = 0;
            } else {
                current_argv[curc++] = tokens[i];
            }
        }
        // last command
        if (curc > 0) {
            current_argv[curc] = NULL;
            int a = curc;
            cmds_storage[cmd_count] = malloc((a+1)*sizeof(char*));
            for (int j=0;j<a;j++) cmds_storage[cmd_count][j] = strdup(current_argv[j]);
            cmds_storage[cmd_count][a] = NULL;
            argc_list[cmd_count] = a;
            cmd_count++;
        }

        if (cmd_count == 0) { free_tokens(tokens, nt); continue; }

        if (cmd_count == 1) {
            // single command: check if redirection tokens included; exec directly
            exec_command(cmds_storage[0], background, infile, outfile, append);
        } else {
            launch_pipeline(cmds_storage, argc_list, cmd_count, background, infile, outfile, append);
        }

        // cleanup
        for (int k=0;k<cmd_count;k++) {
            for (int j=0; cmds_storage[k][j] != NULL; j++) free(cmds_storage[k][j]);
            free(cmds_storage[k]);
        }
        if (infile) free(infile);
        if (outfile) free(outfile);
        free_tokens(tokens, nt);
    }
    return 0;
}
