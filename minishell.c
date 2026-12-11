#include <fcntl.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

static int shell_running = 1;

typedef struct {
    char *name;
    int (*function)(char **args);
} command_entry;

typedef struct {
    int active;
    char *op;
    char *file;
} redirect_parameter;

typedef struct {
    const char *op;
    void (*apply)(char **args, char *file);
} redirect_entry;

char *user_input_command();
char **arg_parser(char *data);
char **semicolon_separate(const char *data);
char **pipe_separate(char *data);
char **logical_separate(const char *data);
int process_line(char *line);
int run_logical(char **logical);
int run_command(char *command);
int run_single_command(char *command);
int run_pipeline(char **parts);
int world_select(char **world_list);
int external_command(char **args);
void variables_parser(char **args);
int builtin_echo(char **args);
int builtin_cd(char **args);
int builtin_pwd(char **args);
int builtin_exit(char **args);
void print_progress();

int main() {
    signal(SIGINT, SIG_IGN);
    print_progress();
    return 0;
}

char *user_input_command() {
    char *command = malloc(100 * sizeof(char));
    if (fgets(command, 100, stdin) == NULL) {
        free(command);
        return NULL;
    }
    command[strcspn(command, "\n")] = '\0';
    return command;
}

char **semicolon_separate(const char *data) {
    if (!data)
        return NULL;
    int command_count = 1;
    for (int i = 0; data[i] != '\0'; i++) {
        if (data[i] == ';')
            command_count++;
    }
    char **command_number = malloc((command_count + 1) * sizeof(char *));
    int part_index = 0;
    int start = 0;
    for (int i = 0;; i++) {
        if (data[i] == ';' || data[i] == '\0') {
            int length = i - start;
            command_number[part_index] = malloc(length + 1);
            if (!command_number[part_index]) {
                for (int k = 0; k < part_index; k++) {
                    free(command_number[k]);
                }
                free(command_number);
                return NULL;
            }
            memcpy(command_number[part_index], data + start, length);
            command_number[part_index][length] = '\0';
            part_index++;
            if (data[i] == '\0')
                break;
            start = i + 1;
        }
    }
    command_number[part_index] = NULL;
    return command_number;
}

char **pipe_separate(char *data) {
    if (!data)
        return NULL;
    int part_count = 1;
    for (int i = 0; data[i] != '\0'; i++)
        if (data[i] == '|')
            part_count++;
    char **parts = malloc((part_count + 1) * sizeof(char *));
    if (!parts)
        return NULL;
    int part_index = 0;
    int start = 0;
    int i = 0;
    for (;; i++) {
        if (data[i] == '|' || data[i] == '\0') {
            int length = i - start;
            parts[part_index] = malloc(length + 1);
            if (!parts[part_index]) {
                for (int k = 0; k < part_index; k++)
                    free(parts[k]);
                free(parts);
                return NULL;
            }
            memcpy(parts[part_index], data + start, length);
            parts[part_index][length] = '\0';
            part_index++;
            if (data[i] == '\0')
                break;
            start = i + 1;
        }
    }
    parts[part_index] = NULL;
    return parts;
}

void redirect_stdout_trunc(char **args, char *file) {
    (void)args;
    int fd = open(file, O_WRONLY | O_CREAT | O_TRUNC, 0664);
    if (fd < 0) {
        perror("open");
        _exit(1);
    }
    if (dup2(fd, STDOUT_FILENO) < 0) {
        perror("dup2");
        close(fd);
        _exit(1);
    }
    close(fd);
}

void redirect_stdout_append(char **args, char *file) {
    (void)args;
    int fd = open(file, O_WRONLY | O_CREAT | O_APPEND, 0664);
    if (fd < 0) {
        perror("open");
        _exit(1);
    }
    if (dup2(fd, STDOUT_FILENO) < 0) {
        perror("dup2");
        close(fd);
        _exit(1);
    }
    close(fd);
}

void redirect_stdin(char **args, char *file) {
    (void)args;
    int fd = open(file, O_RDONLY);
    if (fd < 0) {
        perror("open");
        _exit(1);
    }
    if (dup2(fd, STDIN_FILENO) < 0) {
        perror("dup2");
        close(fd);
        _exit(1);
    }
    close(fd);
}

void redirect_stderr(char **args, char *file) {
    (void)args;
    int fd = open(file, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
        perror("open");
        _exit(1);
    }
    if (dup2(fd, STDERR_FILENO) < 0) {
        perror("dup2");
        close(fd);
        _exit(1);
    }
    close(fd);
}

char **arg_parser(char *data) {
    char **args = malloc(100 * sizeof(char *));
    if (!args)
        return NULL;
    int word_index = 0;
    int word_started = 0;
    for (int i = 0; data[i] != '\0'; i++) {
        if (data[i] != ' ' && data[i] != '\t') {
            if (!word_started) {
                if (word_index >= 99)
                    break;
                args[word_index] = &data[i];
                word_started = 1;
            }
        } else {
            if (word_started) {
                data[i] = '\0';
                word_index++;
                word_started = 0;
            }
        }
    }
    if (word_started) {
        word_index++;
    }
    args[word_index] = NULL;
    return args;
}

// new commands : || and &&
// functions required for these commands :
//
// parser for the || and && signs -> will be inside a single func and will
// return whichever sign was used
// a separate execution mechanism function will be written for || -> this
// function will take values from outside, it must have the exit codes of the
// commands written before and after itself -> since it is the or operator, if
// the command before it is 1, i.e. failed, the second command is executed
// a separate execution mechanism function will be written for && -> this
// function will take values from outside, it must have the exit codes of the
// commands written before and after itself -> since it is the and operator, if
// the command before it returned 0, i.e. succeeded, it will run the 2nd command
// as well
// a runner function will be written that gathers these functions under a single
// roof; in this function, if a value came from the parser function, it checks
// which operator that value is, then the operator-specific function is called
// accordingly
// at the end of the func a status code is returned, together with the necessary
// memory checks
//
char **logical_separate(const char *data) {
    if (!data)
        return NULL;
    // How many parts will there be? (number of operators * 2 + 1)
    int part_count = 1;
    for (int i = 0; data[i] != '\0'; i++) {
        if ((data[i] == '&' && data[i + 1] == '&') ||
            (data[i] == '|' && data[i + 1] == '|')) {
            part_count += 2; // command + operator
            i++;             // skip the second character
        }
    }
    char **parts = malloc((part_count + 1) * sizeof(char *));
    if (!parts)
        return NULL;
    int part_index = 0;
    int start = 0;
    for (int i = 0;; i++) {
        int op_found = 0;
        int op_length = 0;
        if (data[i] == '&' && data[i + 1] == '&') {
            op_found = 1;
            op_length = 2;
        } else if (data[i] == '|' && data[i + 1] == '|') {
            op_found = 1;
            op_length = 2;
        } else if (data[i] == '\0') {
            op_found = 1;
            op_length = 0;
        }
        if (op_found) {
            int length = i - start;
            if (length > 0) {
                parts[part_index] = malloc(length + 1);
                if (!parts[part_index]) {
                    for (int k = 0; k < part_index; k++)
                        free(parts[k]);
                    free(parts);
                    return NULL;
                }
                memcpy(parts[part_index], data + start, length);
                parts[part_index][length] = '\0';
                part_index++;
            }
            if (op_length == 0)
                break; // last one
            // Add the operator as a separate part
            parts[part_index] = malloc(op_length + 1);
            if (!parts[part_index]) {
                for (int k = 0; k < part_index; k++)
                    free(parts[k]);
                free(parts);
                return NULL;
            }
            memcpy(parts[part_index], data + i, op_length);
            parts[part_index][op_length] = '\0';
            part_index++;
            i += op_length - 1;
            start = i + 1;
        }
    }
    parts[part_index] = NULL;
    return parts;
}

int process_line(char *line) {
    char **commands = semicolon_separate(line); // first split by ';'
    if (!commands)
        return 1;
    int last_exit = 0;
    for (int i = 0; commands[i] != NULL; i++) {
        if (commands[i][0] == '\0')
            continue; // skip empty part
        char **logical = logical_separate(commands[i]);
        if (!logical)
            continue;
        last_exit = run_logical(logical);
        for (int j = 0; logical[j] != NULL; j++)
            free(logical[j]);
        free(logical);
    }
    for (int i = 0; commands[i] != NULL; i++)
        free(commands[i]);
    free(commands);
    return last_exit;
}

int run_logical(char **logical) {
    int previous = 1;
    for (int j = 0; logical[j] != NULL; j++) {
        if (strcmp(logical[j], "&&") == 0) {
            if (!previous)
                break;
            continue;
        }
        if (strcmp(logical[j], "||") == 0) {
            if (previous)
                break;
            continue;
        }
        int exit_code = run_command(logical[j]);
        previous = (exit_code == 0);
    }
    return previous ? 0 : 1;
}

void variables_parser(char **args) {
    char *value;
    if (!args)
        return;
    for (int i = 0; args[i] != NULL; i++) {
        if (strcmp(args[i], "~") == 0) {
            value = getenv("HOME");
            if (value)
                args[i] = value;
        } else if (args[i][0] == '$' && args[i][1] != '\0') {
            value = getenv(args[i] + 1);
            if (value)
                args[i] = value;
            else
                args[i] = "";
        }
    }
}

static redirect_parameter redirect_parser(char **args) {
    redirect_parameter inform = {0, NULL, NULL};
    static const char *ops[] = {">", ">>", "<", "2>", NULL};
    for (int i = 0; args[i] != NULL; i++) {
        for (int j = 0; ops[j] != NULL; j++) {
            if (strcmp(ops[j], args[i]) == 0) {
                if (args[i + 1] == NULL) {
                    fprintf(stderr, "redirection file name is missing\n");
                    inform.active = -1;
                    return inform;
                }
                inform.active = 1;
                inform.file = args[i + 1];
                inform.op = args[i];
                int k = i;
                while (args[k + 2] != NULL) {
                    args[k] = args[k + 2];
                    k++;
                }
                args[k] = NULL;
                return inform;
            }
        }
    }
    return inform;
}

static void redirect_run(char **args, redirect_parameter inform) {
    if (inform.active != 1 || inform.op == NULL || inform.file == NULL) {
        return;
    }
    static const redirect_entry redirect_table[] = {
        {">", redirect_stdout_trunc},
        {">>", redirect_stdout_append},
        {"<", redirect_stdin},
        {"2>", redirect_stderr},
        {NULL, NULL}};
    for (int i = 0; redirect_table[i].op != NULL; i++) {
        if (strcmp(inform.op, redirect_table[i].op) == 0) {
            redirect_table[i].apply(args, inform.file);
            return;
        }
    }
    fprintf(stderr, "unknown redirection operator: %s\n", inform.op);
}

int run_pipeline(char **parts) {
    int n = 0;
    if (parts == NULL || parts[0] == NULL)
        return 0;
    while (parts[n] != NULL)
        n++;
    int fd[2];
    pid_t pids[n];
    int prev_read = -1;
    for (int i = 0; i < n; i++) {
        char **args = arg_parser(parts[i]);
        if (!args) {
            if (prev_read != -1)
                close(prev_read);
            for (int k = 0; k < i; k++)
                waitpid(pids[k], NULL, 0);
            return 1;
        }
        variables_parser(args);
        redirect_parameter inform = redirect_parser(args);
        if (inform.active == -1) {
            if (prev_read != -1)
                close(prev_read);
            for (int k = 0; k < i; k++)
                waitpid(pids[k], NULL, 0);
            free(args);
            return 1;
        }
        if (i < n - 1) {
            if (pipe(fd) < 0) {
                perror("pipe");
                if (prev_read != -1)
                    close(prev_read);
                for (int k = 0; k < i; k++)
                    waitpid(pids[k], NULL, 0);
                free(args);
                return 1;
            }
        }
        pids[i] = fork();
        if (pids[i] < 0) {
            perror("fork");
            if (prev_read != -1)
                close(prev_read);
            if (i < n - 1) {
                close(fd[0]);
                close(fd[1]);
            }
            for (int k = 0; k < i; k++)
                waitpid(pids[k], NULL, 0);
            free(args);
            return 1;
        }
        if (pids[i] == 0) {
            // CHILD
            if (prev_read != -1)
                dup2(prev_read, STDIN_FILENO);
            if (i < n - 1)
                dup2(fd[1], STDOUT_FILENO);
            if (prev_read != -1)
                close(prev_read);
            if (i < n - 1) {
                close(fd[0]);
                close(fd[1]);
            }
            redirect_run(args, inform);
            if (args[0] == NULL)
                _exit(0);
            execvp(args[0], args);
            perror("execvp");
            _exit(127);
        }
        if (prev_read != -1)
            close(prev_read);
        if (i < n - 1) {
            close(fd[1]);
            prev_read = fd[0];
        }
        free(args);
    }
    if (prev_read != -1)
        close(prev_read);
    int last_exit = 0;
    for (int i = 0; i < n; i++) {
        int status;
        waitpid(pids[i], &status, 0);
        if (i == n - 1) {
            last_exit = WIFEXITED(status) ? WEXITSTATUS(status) : 1;
        }
    }
    return last_exit;
}

int builtin_echo(char **args) {
    for (int i = 1; args[i]; i++) {
        if (i > 1)
            printf(" ");
        printf("%s", args[i]);
    }
    printf("\n");
    return 0;
}

int builtin_exit(char **args) {
    int status = (args[1]) ? atoi(args[1]) : 0;
    printf("terminating process...\n");
    shell_running = 0;
    return status;
}

int external_command(char **args) {
    pid_t pid = fork();
    if (pid == 0) {
        signal(SIGINT, SIG_DFL);
        execvp(args[0], args);
        perror("execvp");
        _exit(127); // execvp failed → exit 127 (command not found)
    } else if (pid > 0) {
        int status;
        waitpid(pid, &status, 0);
        if (WIFEXITED(status))
            return WEXITSTATUS(status); // ← exit code
        return 1;                       // 1 if it was killed by a signal
    } else {
        perror("fork");
        return 1;
    }
}

int builtin_cd(char **args) {
    if (args[1] == NULL) {
        char *home = getenv("HOME");
        if (home)
            chdir(home);
        return 0;
    } else {
        if (chdir(args[1]) != 0) {
            perror("cd");
            return 1;
        }
    }
}

int builtin_pwd(char **args) {
    (void)args;
    char buf[1024];
    if (getcwd(buf, sizeof(buf)) != NULL)
        printf("%s\n", buf);
    else
        perror("pwd");
    return 0;
}

int world_select(char **world_list) { // word parsing part
    static command_entry separator[] = {{"echo", builtin_echo},
                                        {"cd", builtin_cd},
                                        {"exit", builtin_exit},
                                        {"pwd", builtin_pwd},
                                        {NULL, NULL}};
    if (!world_list || world_list[0] == NULL)
        return 0;
    for (int i = 0; separator[i].name != NULL; i++) {
        if (strcmp(world_list[0], separator[i].name) == 0) {
            return separator[i].function(world_list);
        }
    }
    return external_command(world_list);
}

int run_single_command(char *command) {
    char **args = arg_parser(command);
    if (!args || args[0] == NULL) {
        free(args);
        return 0; // empty command → success
    }
    variables_parser(args);
    redirect_parameter inform = redirect_parser(args);
    int exit_code = 0;
    if (inform.active == 1) {
        // redirection present → fork + redirect_run + world_select
        pid_t pid = fork();
        if (pid == 0) {
            redirect_run(args, inform);
            if (args[0] == NULL)
                _exit(0);
            world_select(args);
        } else if (pid > 0) {
            int status;
            waitpid(pid, &status, 0);
            exit_code = WIFEXITED(status) ? WEXITSTATUS(status) : 1;
        } else {
            perror("fork");
            exit_code = 1;
        }
    } else if (inform.active != -1) {
        // no redirection → world_select
        exit_code = world_select(args);
    } else {
        // invalid redirection
        exit_code = 1;
    }
    free(args);
    return exit_code;
}

int run_command(char *command) {
    char **parts = pipe_separate(command);
    if (!parts)
        return 1;
    int exit_code = 0;
    if (parts[1] == NULL) {
        // no pipe → single command
        exit_code = run_single_command(parts[0]);
    } else {
        // pipe present → run_pipeline
        exit_code = run_pipeline(parts);
    }
    for (int i = 0; parts[i] != NULL; i++)
        free(parts[i]);
    free(parts);
    return exit_code;
}

void print_progress() {
    while (shell_running) {
        printf("mini_shell>: ");
        char *line = user_input_command();
        if (!line) {
            printf("\n");
            break;
        }
        process_line(line); // ← use process_line
        free(line);
    }
}
